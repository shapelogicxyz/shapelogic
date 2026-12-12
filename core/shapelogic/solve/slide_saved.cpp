// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from src/lib/sliding.cpp's solver state, with the saved search
// that is new: the names of a problem's saved searches and their folders,
// state.bin, what a pause kept of the level it cut short beside it
// (partial.bin), the log's texts of what is saved (cleanup item 21.1 moved them
// here from sliding_search.cpp), and a saved search that keeps every level
// made into one with a window of levels (convertToWindow).
#include "shapelogic/solve/slide_store.h"

#include "shapelogic/base/assert.h"
#include "shapelogic/base/binary_io.h"
#include "shapelogic/base/error.h"
#include "shapelogic/base/fnv1a.h"
#include "shapelogic/base/system.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/solve/slide_offload.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <istream>
#include <optional>
#include <ostream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(__APPLE__)
#include <malloc/malloc.h>
#elif defined(__GLIBC__)
#include <malloc.h>
#endif

namespace sl::sliding::detail {

namespace {

// The magic of state.bin.
constexpr std::array<char, 8> kStateMagic = {'B', 'T', 'S', 'L', 'S', 'V', '0', '1'};
// A search from both ends with nested slides, which also names the goal
// end's visited sets. A name of its own, so that a build from before such
// searches takes the state for none of its own rather than carry the goal
// end on with the moves made forwards; every other search is saved as it
// always was, and read by any build.
constexpr std::array<char, 8> kStateMagicBothNested = {'B', 'T', 'S', 'L', 'S', 'V', '0', '2'};
// A search that keeps a window of levels (SlideSettings::window): the
// window and the repeats found at its edge after the two flags, each end's
// `stored` the window's levels before its newest two, and no visited sets.
// A name of its own, so that a build from before the window takes the
// state for none of its own rather than carry it on as a search that kept
// every level.
constexpr std::array<char, 8> kStateMagicWindow = {'B', 'T', 'S', 'L', 'S', 'V', '0', '3'};
// A search with a window of levels whose two ends met (SavedSearch::met):
// after the two flags the window and the repeats at its edge, the ends'
// depths, the arrangement they met at, the pieces kept as one, and the
// paths made of the halves so far (the first half searched on the board,
// the path made of both, the relaxed puzzle's first half; each a count of
// states, 0 until it is made); no level is named. A name of its own, so
// that a build from before the halves takes the state for none of its own.
constexpr std::array<char, 8> kStateMagicMet = {'B', 'T', 'S', 'L', 'S', 'V', '0', '6'};
// The meeting as the builds before the halves searched on the board saved
// it (never released): one path, the first half, searched with the whole's
// keys and puzzle, so of no use to these halves. Read as the meeting with
// nothing of its path made.
constexpr std::array<char, 8> kStateMagicMetBefore = {'B', 'T', 'S', 'L', 'S', 'V', '0', '4'};
// A search that keeps every level and moved some of the levels it keeps for
// tracing back to an offload folder (decision 0050): written as the search
// would be without them (BTSLSV01's or BTSLSV02's fields, which of them told
// by the flags), then the offload folders and where each kept level is. A
// name of its own, so that a build from before the offload folder takes the
// state for none of its own rather than look for those levels in the
// search's folder; a search with none moved is written as ever.
constexpr std::array<char, 8> kStateMagicOffload = {'B', 'T', 'S', 'L', 'S', 'V', '0', '5'};
// A search with a window of levels that moved some of its window's levels to
// an offload folder because its own disk was full (decision 0054): written
// as BTSLSV03 is, then the offload folders and where each window level is
// (each end's level before the newest and its newest, then its stored
// levels). A name of its own, so that a build from before takes the state
// for none of its own rather than look for those levels in the search's
// folder; a window search with none moved is written as BTSLSV03.
constexpr std::array<char, 8> kStateMagicWindowOffload = {'B', 'T', 'S', 'L', 'S', 'V', '0', '7'};
// A search with a window of levels carried on as the relaxed puzzle's from a
// saved search that keeps every level and tells every stop apart
// (docs/SLIDE-RELAXED-SWITCH-PLAN.md; SavedSide::carriedFrom above 0 at an
// end): written as BTSLSV03 is, then for each end the depth it was carried
// on from and its wall (a count, then each level and its file's name, the
// oldest first), then the arrangements the saved search had visited
// (SavedSearch::carriedVisited), then the offload folders as BTSLSV07 has
// them, here a count that may be 0 with nothing after it (such a search
// moves its window's levels as any does; the wall is never moved). A name
// of its own, so that a build from before takes the state for none of its
// own rather than carry it on as a search of the relaxed puzzle from its
// first move, whose first levels need no wall.
// Last, and only while there is one, the saved search it was made from
// that is still to be deleted (SavedSearch::source: a byte of 1, then its
// name, each end's depth and what it had visited when the search was made
// from it). A state that ends before it names none: so does every state
// written before the search deleted that saved search by itself. A window
// of the board's own keys made from a saved search (ranked keys, or its
// levels linked) is written so too while it has that saved search to
// delete, with no cut and no wall; without one it is BTSLSV03 or 07, as
// ever.
constexpr std::array<char, 8> kStateMagicCarried = {'B', 'T', 'S', 'L', 'S', 'V', '0', '8'};
// The meeting of such a search (SavedSearch::met with a cut, or with a
// saved search still to delete): written as BTSLSV06 is, then each end's
// cut and the arrangements the saved search had visited, and last, while
// there is one, the saved search still to be deleted, as BTSLSV08 has it.
// A name of its own, so that a build from before takes the state for none
// of its own rather than take the moves at the meeting for the relaxed
// puzzle's fewest, which its halves would be held to.
constexpr std::array<char, 8> kStateMagicCarriedMet = {'B', 'T', 'S', 'L', 'S', 'V', '0', '9'};
// A search that keeps every level cut for Free Disk and Continue
// (SavedSearch::cutForSwitch; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, item 2):
// written as BTSLSV01 is up to the sides, which name only the levels a
// switch takes besides each end's newest two; no visited sets; then the
// offload folders as BTSLSV05 has them, here a count that may be 0 with
// nothing after it. A name of its own, so that a build from before takes the
// state for none of its own rather than carry it on as a search that keeps
// every level, whose levels and visited sets are gone.
constexpr std::array<char, 8> kStateMagicCut = {'B', 'T', 'S', 'L', 'S', 'V', '1', '0'};
// kPartsFile, what a pause kept of the level it cut short (SavedParts), in
// the family of the folder's other files. Version 1 (group C of
// SLIDE-PAUSE-KEEP-WORK-PLAN): the passes done of a level made in parts,
// their parts and counts. Version 2 (group D), the one written: the same
// fields in the same order, of a level made at once too, then the other
// end's depth, the blocks expanded of the pass the pause halted (the first
// arrangement not expanded, the runs' files), and a checksum of every byte
// before it (FNV-1a: the arrangement the expansion goes on from is checked
// by nothing else). A build that reads only version 1 takes version 2 for
// none of its own, and makes the level again.
constexpr std::array<char, 8> kPartsMagic1 = {'B', 'T', 'S', 'L', 'P', 'T', '0', '1'};
constexpr std::array<char, 8> kPartsMagic = {'B', 'T', 'S', 'L', 'P', 'T', '0', '2'};
// The most parts a sidecar names, and runs of a kind, and the longest name:
// more is a damaged file (a pass's merge writes a part a thread; a thread's
// builder a run each time it fills).
constexpr std::uint32_t kMaxSavedParts = 1U << 20;
constexpr std::uint32_t kMaxPartName = 64;
// The most bytes a sidecar is read from: more is no sidecar (three lists of
// kMaxSavedParts names stay below it).
constexpr std::uint64_t kMaxPartsBytes = std::uint64_t{1} << 28;
// The most levels a wall is taken to have: more is a damaged file.
constexpr std::uint32_t kMaxWallLevels = 4096;
// The longest offload folder's path a state holds: more is a damaged file.
constexpr std::uint32_t kMaxOffloadPath = 4096;
// The most offload folders a state names: more is a damaged file.
constexpr std::uint32_t kMaxOffloadDirs = 1000;
// The most pieces and the most states of a half a state is taken to hold:
// more is a damaged file.
constexpr std::uint32_t kMaxSavedPieces = 100000;
constexpr std::uint32_t kMaxSavedStates = 10000000;

using binary::get;
using binary::put;

void putString(std::ostream& out, const std::string& s) {
  put(out, static_cast<std::uint32_t>(s.size()));
  out.write(s.data(), static_cast<std::streamsize>(s.size()));
}

bool getString(std::istream& in, std::string& s, std::uint32_t most = 64) {
  std::uint32_t n = 0;
  get(in, n);
  if (!in || n > most) {
    return false;
  }
  s.resize(n);
  in.read(s.data(), n);
  return static_cast<bool>(in);
}

// Whether a state's offload folder is a folder of the search's own (named
// as the search's folder is, in an absolute path): a damaged state must
// not name another folder to be deleted with the search.
bool ownOffloadDir(const std::string& dir, const std::filesystem::path& searchDir) {
  const std::filesystem::path p(dir);
  return p.is_absolute() && p.filename() == searchDir.filename() && p.has_parent_path() &&
         p.parent_path() != p.root_path();
}

// Whether a state is of a search carried on as the relaxed puzzle's
// (SavedSide::carriedFrom), its ends met or not.
bool anyCut(const SavedSearch& st) {
  return st.window != 0 &&
         std::ranges::any_of(st.side, [](const SavedSide& s) { return s.carriedFrom != 0; });
}
bool carriedOn(const SavedSearch& st) {
  return !st.met && anyCut(st);
}

// Whether a state is written with the fields of such a search (BTSLSV08,
// or BTSLSV09 once its ends have met): one carried on so, or any search
// with a window that still has the saved search it was made from to delete
// (SavedSearch::source).
bool madeFromSaved(const SavedSearch& st) {
  return st.window != 0 && (anyCut(st) || st.source.toFree);
}

// The saved search a state names as still to be deleted (SavedSource), as
// BTSLSV08 and BTSLSV09 hold it: the last thing in the state, and only
// when there is one. A byte of 1, then its name, its ends' depths and what
// it had visited; once its deletion is begun a byte of 2 in place of the 1,
// and after those the bytes the deletion frees (SavedSource::bytes). A saved
// search with a window of levels (SavedSource::window) is a byte of 3, or of
// 4 once its deletion is begun, and its window after what it had visited.
constexpr std::uint8_t kSourceToFree = 1;
constexpr std::uint8_t kSourceBegun = 2;
constexpr std::uint8_t kSourceWindowToFree = 3;
constexpr std::uint8_t kSourceWindowBegun = 4;

void putSource(std::ostream& out, const SavedSource& source) {
  if (source.toFree) {
    const bool begun = source.bytes != 0;
    if (source.window != 0) {
      put(out, begun ? kSourceWindowBegun : kSourceWindowToFree);
    } else {
      put(out, begun ? kSourceBegun : kSourceToFree);
    }
    put(out, source.searchKey);
    put(out, static_cast<std::uint32_t>(source.depth[0]));
    put(out, static_cast<std::uint32_t>(source.depth[1]));
    put(out, source.visited);
    if (source.window != 0) {
      put(out, static_cast<std::uint32_t>(source.window));
    }
    if (begun) {
      put(out, source.bytes);
    }
  }
}

// Whether the saved search a state names as still to be deleted can be the
// one the state's search was made from: no deeper at either end and with
// no more visited than the search is now, and of a search carried on as
// the relaxed puzzle's exactly its cuts and its count before.
bool sourceFits(const SavedSearch& st) {
  const SavedSource& source = st.source;
  if (!source.toFree) {
    return true;
  }
  for (int i = 0; i < 2; i++) {
    if (source.depth[i] > st.side[i].depth ||
        (anyCut(st) && source.depth[i] != st.side[i].carriedFrom)) {
      return false;
    }
  }
  return source.visited <= st.visited && (!anyCut(st) || source.visited == st.carriedVisited);
}

// (A state that ends here names none; what follows is that record whole,
// and nothing after it.)
bool getSource(std::istream& in, SavedSource& source) {
  source = SavedSource{};
  if (!in) {
    return false;
  }
  if (in.peek() == std::istream::traits_type::eof()) {
    return true;
  }
  std::uint8_t toFree = 0;
  std::uint32_t start = 0;
  std::uint32_t goal = 0;
  get(in, toFree);
  get(in, source.searchKey);
  get(in, start);
  get(in, goal);
  get(in, source.visited);
  const bool windowed = toFree == kSourceWindowToFree || toFree == kSourceWindowBegun;
  if (in && windowed) {
    std::uint32_t window = 0;
    get(in, window);
    if (!in || window < kSlideMinWindow) {
      return false;
    }
    source.window = window;
  }
  if (in && (toFree == kSourceBegun || toFree == kSourceWindowBegun)) {
    // (a deletion begun frees something: its state at least)
    get(in, source.bytes);
    if (source.bytes == 0) {
      return false;
    }
  }
  if (!in ||
      (toFree != kSourceToFree && toFree != kSourceBegun && !windowed) ||
      in.peek() != std::istream::traits_type::eof()) {
    return false;
  }
  source.toFree = true;
  source.depth[0] = start;
  source.depth[1] = goal;
  return true;
}

// Whether any level of a state is in an offload folder.
bool anyOffloaded(const SavedSearch& st) {
  return std::ranges::any_of(st.side, [](const SavedSide& s) {
    return s.prevAt != 0 || s.curAt != 0 ||
           std::ranges::any_of(s.storedAt, [](std::uint32_t at) { return at != 0; });
  });
}

// The file `name` of a saved search in `dir`, at `at` (SavedSide::storedAt).
std::filesystem::path placed(const std::filesystem::path& dir, const SavedSearch& st,
                             const std::string& name, std::uint32_t at) {
  if (at == 0 || at > st.offloadDirs.size()) {
    return dir / name;
  }
  return std::filesystem::path(st.offloadDirs[at - 1]) / name;
}

// An arrangement of n pieces: each piece's x, y, z and orientation.
void putPlaces(std::ostream& out, const SlideState& state) {
  for (const Place& p : state.places) {
    put(out, static_cast<std::int32_t>(p.x));
    put(out, static_cast<std::int32_t>(p.y));
    put(out, static_cast<std::int32_t>(p.z));
    put(out, static_cast<std::uint8_t>(p.trans));
  }
}

bool getPlaces(std::istream& in, std::uint32_t n, SlideState& state) {
  state.places.resize(n);
  for (Place& p : state.places) {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t z = 0;
    std::uint8_t trans = 0;
    get(in, x);
    get(in, y);
    get(in, z);
    get(in, trans);
    p = Place{x, y, trans, z};
  }
  return static_cast<bool>(in);
}

}  // namespace

void releaseFreeMemory() {
#if defined(__APPLE__)
  malloc_zone_pressure_relief(nullptr, 0);
#elif defined(__GLIBC__)
  malloc_trim(0);
#endif
}

std::uint64_t problemKeyOf(const Puzzle& puzzle, const Problem& problem) {
  Fnv1a f;
  f.u32(2U);  // the saved format
  if (problem.getUid() != 0) {
    f.u64(problem.getUid());
  }
  const Voxel& tray = problem.resultShape(puzzle);
  f.u32(tray.getX());
  f.u32(tray.getY());
  f.u32(tray.getZ());
  for (unsigned int i = 0; i < tray.getXYZ(); i++) {
    f.i32(tray.getState(i));
    f.u32(problem.slideMarks().start(i));
    f.u32(problem.slideMarks().goal(i));
  }
  for (unsigned int part = 0; part < problem.getNumberOfParts(); part++) {
    const Voxel& shape = problem.partShape(puzzle, part);
    f.u32(shape.getX());
    f.u32(shape.getY());
    f.u32(shape.getZ());
    for (unsigned int i = 0; i < shape.getXYZ(); i++) {
      f.i32(shape.getState(i));
    }
    f.u32(problem.getPartMinimum(part));
    f.u32(problem.getPartMaximum(part));
  }
  return f.value();
}

std::string folderName(std::uint64_t key) {
  char name[40];
  std::snprintf(name, sizeof(name), "slide-%016llx", static_cast<unsigned long long>(key));
  return name;
}

std::string secondsText(std::chrono::steady_clock::duration d) {
  char t[32];
  std::snprintf(t, sizeof(t), "%.1f s", std::chrono::duration<double>(d).count());
  return t;
}

namespace {

// The saved search a state names as still to be deleted, for the log.
std::string sourceText(const SavedSource& source) {
  if (!source.toFree) {
    return "";
  }
  return "; made from the saved search " + folderName(source.searchKey) + " (" +
         std::to_string(source.depth[0]) + " + " + std::to_string(source.depth[1]) +
         " moves deep, " + std::to_string(source.visited) + " arrangements visited" +
         (source.window != 0 ? ", a window of " + std::to_string(source.window) + " levels"
                             : std::string()) +
         "), which is still to be deleted" +
         (source.bytes != 0 ? " (its deletion begun: " + std::to_string(source.bytes) + " bytes)"
                            : std::string());
}

}  // namespace

std::string savedText(const SavedSearch& st) {
  std::string t;
  if (st.met) {
    // no level is named: where the ends met, and how far the halves are
    return t.append("the two ends met, the start end ")
        .append(std::to_string(st.side[0].depth))
        .append(" moves deep and the goal end ")
        .append(std::to_string(st.side[1].depth))
        .append(", at an arrangement of ")
        .append(std::to_string(st.meeting.places.size()))
        .append(" pieces; no level kept; the first half of the path ")
        .append(st.firstHalf.empty() && st.boardPath.empty() ? "not made yet" : "made")
        .append(st.boardPath.empty() ? "" : ", the path on the board made")
        .append(st.relaxedFirstHalf.empty() ? "" : ", the relaxed puzzle's first half made")
        .append(anyCut(st) ? "; carried on as the relaxed puzzle's from " +
                                 std::to_string(st.side[0].carriedFrom) + " + " +
                                 std::to_string(st.side[1].carriedFrom) + " moves deep, " +
                                 std::to_string(st.carriedVisited) + " arrangements visited before"
                           : std::string())
        .append("; ")
        .append(std::to_string(st.visited))
        .append(" arrangements visited, a window of ")
        .append(std::to_string(st.window))
        .append(" levels")
        .append(sourceText(st.source));
  }
  for (int i = 0; i < 2; i++) {
    const SavedSide& s = st.side[i];
    if (i == 1 && !st.bidirectional) {
      t.append("; no goal end");
      continue;
    }
    t.append(i == 0 ? "the start end " : "; the goal end ")
        .append(std::to_string(s.depth))
        .append(" moves deep (newest level ")
        .append(s.cur.empty() ? "none" : s.cur)
        .append(s.curAt != 0 ? "@" + std::to_string(s.curAt) : std::string())
        .append(", the one before ")
        .append(s.prev.empty() ? "none" : s.prev)
        // moved to the offload folder of that number (decision 0054)
        .append(s.prevAt != 0 ? "@" + std::to_string(s.prevAt) : std::string())
        .append("; kept levels");
    if (s.stored.empty()) {
      t.append(" none");
    }
    for (std::size_t k = 0; k < s.stored.size(); k++) {
      const auto& [level, name] = s.stored[k];
      t.append(" ").append(std::to_string(level)).append("=").append(name);
      if (k < s.storedAt.size() && s.storedAt[k] != 0) {
        // moved to the offload folder of that number (decision 0050)
        t.append("@").append(std::to_string(s.storedAt[k]));
      }
    }
    if (s.carriedFrom != 0 || !s.wall.empty()) {
      // carried on as the relaxed puzzle's (docs/SLIDE-RELAXED-SWITCH-PLAN.md)
      t.append("; carried on from ")
          .append(std::to_string(s.carriedFrom))
          .append(" moves deep, wall");
      if (s.wall.empty()) {
        t.append(" none");
      }
      for (const auto& [level, name] : s.wall) {
        t.append(" ").append(std::to_string(level)).append("=").append(name);
      }
    }
    t.append(")");
  }
  for (int i = 0; i < 2; i++) {
    const std::vector<std::string>& sets = i == 0 ? st.visitedSets : st.goalVisitedSets;
    if (i == 1 && sets.empty()) {
      continue;
    }
    if (st.window != 0) {
      // a window of levels has none
      break;
    }
    t.append(i == 0 ? "; visited sets" : "; the goal end's visited sets");
    if (sets.empty()) {
      t.append(" none");
    }
    for (const std::string& name : sets) {
      t.append(" ").append(name);
    }
  }
  t.append("; ")
      .append(std::to_string(st.visited))
      .append(" arrangements visited, ")
      .append(carriedOn(st) ? std::to_string(st.carriedVisited) + " of them before it was carried on, "
                            : std::string())
      .append(st.window != 0 ? "a window of " + std::to_string(st.window) + " levels, " : "")
      .append("interval ")
      .append(std::to_string(st.interval))
      .append(", next file number ")
      .append(std::to_string(st.fileNumber));
  for (std::size_t k = 0; k < st.offloadDirs.size(); k++) {
    t.append(k == 0 ? "; offload folders " : ", ")
        .append(std::to_string(k + 1))
        .append("=")
        .append(st.offloadDirs[k]);
  }
  if (st.cutForSwitch) {
    t.append("; cut for a switch to newest moves only (Free Disk and Continue): it keeps only the "
             "levels the switch takes, and only a switch carries it on");
  }
  return t.append(sourceText(st.source));
}

std::string folderText(const std::filesystem::path& dir) {
  std::error_code ec;
  std::uint64_t files = 0;
  std::uint64_t bytes = 0;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    files++;
    const std::uintmax_t n = e.file_size(ec);
    bytes += ec ? 0 : n;
  }
  return std::to_string(files) + (files == 1 ? " file, " : " files, ") + bytesText(bytes);
}

bool writeState(const std::filesystem::path& dir, const SavedSearch& st) {
  const Result<void> written = io::writeFileStreamed(dir / "state.bin", [&](std::ostream& out) {
    const bool window = st.window != 0;
    // (only a search that keeps every level is cut)
    const bool cut = st.cutForSwitch && !window && !st.met;
    const bool bothNested = !window && !cut && st.nested && st.bidirectional;
    // (a meeting names no level)
    const bool offloaded = !st.met && anyOffloaded(st);
    const bool carried = !st.met && !cut && madeFromSaved(st);
    const bool carriedMet = st.met && madeFromSaved(st);
    out.write(cut                      ? kStateMagicCut.data()
              : carriedMet             ? kStateMagicCarriedMet.data()
              : st.met                 ? kStateMagicMet.data()
              : carried                ? kStateMagicCarried.data()
              : window && offloaded    ? kStateMagicWindowOffload.data()
              : window                 ? kStateMagicWindow.data()
              : offloaded  ? kStateMagicOffload.data()
              : bothNested ? kStateMagicBothNested.data()
                           : kStateMagic.data(),
              kStateMagic.size());
    put(out, st.problemKey);
    put(out, st.searchKey);
    put(out, st.visited);
    put(out, st.oneWayRepeats);
    put(out, st.interval);
    put(out, st.fileNumber);
    put(out, static_cast<std::uint8_t>(st.nested ? 1 : 0));
    put(out, static_cast<std::uint8_t>(st.bidirectional ? 1 : 0));
    if (window || st.met) {
      put(out, static_cast<std::uint32_t>(st.window));
      put(out, st.windowEdgeRepeats);
    }
    if (st.met) {
      put(out, st.side[0].depth);
      put(out, st.side[1].depth);
      put(out, static_cast<std::uint32_t>(st.meeting.places.size()));
      putPlaces(out, st.meeting);
      for (const unsigned int first : st.alike) {
        put(out, static_cast<std::uint32_t>(first));
      }
      for (const std::vector<SlideState>* path :
           {&st.firstHalf, &st.boardPath, &st.relaxedFirstHalf}) {
        put(out, static_cast<std::uint32_t>(path->size()));
        for (const SlideState& state : *path) {
          putPlaces(out, state);
        }
      }
      if (carriedMet) {
        for (const SavedSide& s : st.side) {
          put(out, static_cast<std::uint32_t>(s.carriedFrom));
        }
        put(out, st.carriedVisited);
        putSource(out, st.source);
      }
      return static_cast<bool>(out);
    }
    for (const SavedSide& s : st.side) {
      put(out, s.depth);
      putString(out, s.prev);
      putString(out, s.cur);
      put(out, static_cast<std::uint32_t>(s.stored.size()));
      for (const auto& [level, name] : s.stored) {
        put(out, level);
        putString(out, name);
      }
    }
    const auto putOffload = [&]() {
      put(out, static_cast<std::uint32_t>(st.offloadDirs.size()));
      for (const std::string& dir : st.offloadDirs) {
        putString(out, dir);
      }
      for (const SavedSide& s : st.side) {
        if (window) {
          put(out, s.prevAt);
          put(out, s.curAt);
        }
        for (std::size_t k = 0; k < s.stored.size(); k++) {
          put(out, k < s.storedAt.size() ? s.storedAt[k] : std::uint32_t{0});
        }
      }
    };
    if (window) {
      if (carried) {
        for (const SavedSide& s : st.side) {
          put(out, static_cast<std::uint32_t>(s.carriedFrom));
          put(out, static_cast<std::uint32_t>(s.wall.size()));
          for (const auto& [level, name] : s.wall) {
            put(out, level);
            putString(out, name);
          }
        }
        put(out, st.carriedVisited);
        if (!offloaded) {
          // no offload folder: the count alone
          put(out, std::uint32_t{0});
        }
      }
      if (offloaded) {
        putOffload();
      }
      if (carried) {
        putSource(out, st.source);
      }
      return static_cast<bool>(out);
    }
    if (cut) {
      // no visited sets; every offload folder it had (a count that may be 0),
      // where each level kept is
      if (st.offloadDirs.empty()) {
        put(out, std::uint32_t{0});
      } else {
        putOffload();
      }
      return static_cast<bool>(out);
    }
    put(out, static_cast<std::uint32_t>(st.visitedSets.size()));
    for (const std::string& name : st.visitedSets) {
      putString(out, name);
    }
    if (bothNested) {
      put(out, static_cast<std::uint32_t>(st.goalVisitedSets.size()));
      for (const std::string& name : st.goalVisitedSets) {
        putString(out, name);
      }
    }
    if (offloaded) {
      putOffload();
    }
    return static_cast<bool>(out);
  });
  return written.has_value();
}

bool readState(const std::filesystem::path& dir, SavedSearch& st, bool whole) {
  return readStateFile(dir / "state.bin", dir, st, whole);
}

bool readStateFile(const std::filesystem::path& file, const std::filesystem::path& dir,
                   SavedSearch& st, bool whole) {
  std::ifstream in(file, std::ios::binary);
  std::array<char, kStateMagic.size()> magic{};
  in.read(magic.data(), magic.size());
  const bool carried = magic == kStateMagicCarried;
  const bool windowOffloaded = magic == kStateMagicWindowOffload;
  const bool offloaded = magic == kStateMagicOffload || windowOffloaded;
  bool bothNested = magic == kStateMagicBothNested;
  const bool metBefore = magic == kStateMagicMetBefore;
  const bool carriedMet = magic == kStateMagicCarriedMet;
  const bool met = magic == kStateMagicMet || metBefore || carriedMet;
  const bool window = magic == kStateMagicWindow || met || windowOffloaded || carried;
  const bool cut = magic == kStateMagicCut;
  if (!in || (magic != kStateMagic && !bothNested && !window && !offloaded && !cut)) {
    return false;
  }
  st.met = met;
  st.cutForSwitch = cut;
  get(in, st.problemKey);
  get(in, st.searchKey);
  if (!whole) {
    return static_cast<bool>(in);
  }
  get(in, st.visited);
  get(in, st.oneWayRepeats);
  get(in, st.interval);
  get(in, st.fileNumber);
  std::uint8_t nested = 0;
  std::uint8_t bidirectional = 0;
  get(in, nested);
  get(in, bidirectional);
  st.nested = nested != 0;
  st.bidirectional = bidirectional != 0;
  if (offloaded && !window) {
    // written as BTSLSV02 is when both flags are on, else as BTSLSV01
    bothNested = st.nested && st.bidirectional;
  }
  st.window = 0;
  if (window) {
    std::uint32_t levels = 0;
    get(in, levels);
    if (!in || levels < kSlideMinWindow) {
      return false;
    }
    st.window = levels;
    get(in, st.windowEdgeRepeats);
  }
  st.carriedVisited = 0;
  st.source = SavedSource{};
  if (met) {
    std::uint32_t n = 0;
    get(in, st.side[0].depth);
    get(in, st.side[1].depth);
    for (SavedSide& s : st.side) {
      s.carriedFrom = 0;
      s.wall.clear();
    }
    get(in, n);
    if (!in || n == 0 || n > kMaxSavedPieces || !getPlaces(in, n, st.meeting)) {
      return false;
    }
    st.alike.resize(n);
    for (unsigned int& first : st.alike) {
      std::uint32_t v = 0;
      get(in, v);
      if (!in || v >= n) {
        return false;
      }
      first = v;
    }
    for (std::vector<SlideState>* path : {&st.firstHalf, &st.boardPath, &st.relaxedFirstHalf}) {
      std::uint32_t states = 0;
      get(in, states);
      if (!in || states > kMaxSavedStates) {
        return false;
      }
      path->resize(states);
      for (SlideState& state : *path) {
        if (!getPlaces(in, n, state)) {
          return false;
        }
      }
      if (metBefore) {
        // its one path is not a half these builds search (kStateMagicMetBefore)
        st.firstHalf.clear();
        break;
      }
    }
    if (carriedMet) {
      // each end's cut, no deeper than the end (which the meeting may have
      // found as it was carried on: C5); what was visited before, no more
      // than all; the saved search still to delete; a cut or such a search
      // at least (the state is written so for nothing else)
      for (SavedSide& s : st.side) {
        std::uint32_t from = 0;
        get(in, from);
        if (!in || from > s.depth) {
          return false;
        }
        s.carriedFrom = from;
      }
      get(in, st.carriedVisited);
      if (!in || st.carriedVisited > st.visited || !getSource(in, st.source) ||
          !madeFromSaved(st) || !sourceFits(st)) {
        return false;
      }
    }
    return static_cast<bool>(in) && st.interval != 0;
  }
  for (SavedSide& s : st.side) {
    get(in, s.depth);
    std::uint32_t n = 0;
    if (!getString(in, s.prev) || !getString(in, s.cur)) {
      return false;
    }
    get(in, n);
    if (!in || n > 1000000) {
      return false;
    }
    s.stored.resize(n);
    for (auto& [level, name] : s.stored) {
      get(in, level);
      if (!getString(in, name)) {
        return false;
      }
    }
  }
  if (cut) {
    // (a cut state names none)
    st.visitedSets.clear();
    st.goalVisitedSets.clear();
  }
  for (std::vector<std::string>* sets : {&st.visitedSets, &st.goalVisitedSets}) {
    if (window || cut || (sets == &st.goalVisitedSets && !bothNested)) {
      break;
    }
    std::uint32_t n = 0;
    get(in, n);
    if (!in || n > 100000) {
      return false;
    }
    sets->resize(n);
    for (std::string& name : *sets) {
      if (!getString(in, name)) {
        return false;
      }
    }
  }
  for (SavedSide& s : st.side) {
    s.carriedFrom = 0;
    s.wall.clear();
  }
  if (carried) {
    // each end's cut and its wall: levels below the depth, rising
    for (SavedSide& s : st.side) {
      std::uint32_t from = 0;
      std::uint32_t n = 0;
      get(in, from);
      get(in, n);
      // (a wall is of an end with a cut: one without has none)
      if (!in || from > s.depth || n > kMaxWallLevels || (n != 0 && from == 0)) {
        return false;
      }
      s.carriedFrom = from;
      s.wall.resize(n);
      for (std::size_t k = 0; k < s.wall.size(); k++) {
        auto& [level, name] = s.wall[k];
        get(in, level);
        if (!getString(in, name) || name.empty() || level >= s.depth ||
            (k > 0 && s.wall[k - 1].first >= level)) {
          return false;
        }
      }
    }
    get(in, st.carriedVisited);
    if (!in || st.carriedVisited > st.visited) {
      return false;
    }
  }
  st.offloadDirs.clear();
  std::uint32_t dirs = 0;
  if (offloaded || carried || cut) {
    get(in, dirs);
    // (a carried-on search's state has the count with or without folders,
    // and so has a cut one)
    if (!in || (dirs == 0 && !carried && !cut) || dirs > kMaxOffloadDirs) {
      return false;
    }
  }
  if (dirs != 0) {
    st.offloadDirs.resize(dirs);
    for (std::string& d : st.offloadDirs) {
      if (!getString(in, d, kMaxOffloadPath) || !ownOffloadDir(d, dir)) {
        return false;
      }
    }
    for (SavedSide& s : st.side) {
      s.prevAt = 0;
      s.curAt = 0;
      if (window) {
        get(in, s.prevAt);
        get(in, s.curAt);
        if (!in || s.prevAt > dirs || s.curAt > dirs) {
          return false;
        }
      }
      s.storedAt.assign(s.stored.size(), 0);
      for (std::uint32_t& at : s.storedAt) {
        get(in, at);
        if (!in || at > dirs) {
          return false;
        }
      }
    }
  } else {
    for (SavedSide& s : st.side) {
      s.storedAt.clear();
      s.prevAt = 0;
      s.curAt = 0;
    }
  }
  // the saved search it was made from, still to be deleted: last (written
  // only for a search carried on, one end at least with a cut, or one that
  // has such a saved search)
  if (carried && (!getSource(in, st.source) || !madeFromSaved(st) || !sourceFits(st))) {
    return false;
  }
  return static_cast<bool>(in) && st.interval != 0 &&
         (window || cut || bothNested == (st.nested && st.bidirectional));
}

namespace {

// A list of files with their arrangements, as kPartsFile holds one.
using NamedSets = std::vector<std::pair<std::string, std::uint64_t>>;

void putNamedSets(std::ostream& out, const NamedSets& sets) {
  put(out, static_cast<std::uint32_t>(sets.size()));
  for (const auto& [name, keys] : sets) {
    putString(out, name);
    put(out, keys);
  }
}

bool getNamedSets(std::istream& in, NamedSets& sets) {
  std::uint32_t count = 0;
  get(in, count);
  if (!in || count > kMaxSavedParts) {
    return false;
  }
  sets.assign(count, {});
  for (auto& [name, keys] : sets) {
    if (!getString(in, name, kMaxPartName)) {
      return false;
    }
    get(in, keys);
  }
  return static_cast<bool>(in);
}

// Whether a list is one a reader takes (getNamedSets).
bool namedSetsFit(const NamedSets& sets) {
  return sets.size() <= kMaxSavedParts && std::ranges::all_of(sets, [](const auto& set) {
    return set.first.size() <= kMaxPartName;
  });
}

// The checksum a sidecar of version 2 ends in: FNV-1a of the bytes before it.
std::uint64_t partsSum(std::string_view bytes) {
  Fnv1a f;
  for (const char c : bytes) {
    f.u8(static_cast<std::uint8_t>(c));
  }
  return f.value();
}

// The fields of a sidecar after its signature, of version `version` (1 or
// 2), from `in`, which holds them and nothing else (of version 2, without
// its checksum): each held to what a sidecar can say. What the search
// makes of them (whether they are of its state) is takeUpKept's.
bool getSavedParts(std::istream& in, unsigned int version, SavedParts& p) {
  std::uint32_t keyWords = 0;
  std::uint32_t end = 0;
  std::uint32_t depth = 0;
  std::uint32_t passes = 0;
  std::uint32_t nextPass = 0;
  get(in, p.problemKey);
  get(in, p.searchKey);
  get(in, keyWords);
  get(in, end);
  get(in, depth);
  get(in, passes);
  get(in, nextPass);
  // (the first version: a level made in parts, a pass of it done)
  if (!in || keyWords == 0 || keyWords > 8 || end > 1 || passes == 0 || passes > kSlideMaxParts ||
      nextPass >= passes || (version == 1 && (passes < 2 || nextPass == 0))) {
    return false;
  }
  p.keyWords = keyWords;
  p.end = end;
  p.depth = depth;
  p.passes = passes;
  p.nextPass = nextPass;
  if (!getString(in, p.cur, kMaxPartName)) {
    return false;
  }
  get(in, p.curBytes);
  get(in, p.curKeys);
  get(in, p.counted);
  get(in, p.oneWayReached);
  get(in, p.oneWayNew);
  get(in, p.edgeRepeats);
  std::uint8_t met = 0;
  get(in, met);
  if (!in || met > 1) {
    return false;
  }
  p.met.assign(met != 0 ? keyWords : 0, 0);
  for (std::uint64_t& w : p.met) {
    get(in, w);
  }
  p.cuts.assign(std::size_t{passes - 1} * keyWords, 0);
  for (std::uint64_t& w : p.cuts) {
    get(in, w);
  }
  p.passSizes.assign(nextPass, 0);
  for (std::uint64_t& size : p.passSizes) {
    get(in, size);
  }
  if (!getNamedSets(in, p.parts)) {
    return false;
  }
  p.otherDepth.reset();
  p.blocks.reset();
  if (version >= 2) {
    std::uint32_t otherDepth = 0;
    std::uint8_t blocks = 0;
    get(in, otherDepth);
    get(in, blocks);
    // (no pass done: nothing but the blocks of the first is kept)
    if (!in || blocks > 1 || (nextPass == 0 && (blocks == 0 || !p.parts.empty()))) {
      return false;
    }
    p.otherDepth = otherDepth;
    if (blocks != 0) {
      SavedBlocks b;
      std::uint8_t next = 0;
      get(in, b.done);
      get(in, b.of);
      get(in, b.keys);
      get(in, next);
      if (!in || next > 1 || b.done > b.of) {
        return false;
      }
      b.next.assign(next != 0 ? keyWords : 0, 0);
      for (std::uint64_t& w : b.next) {
        get(in, w);
      }
      if (!getNamedSets(in, b.runs) || !getNamedSets(in, b.oneWay)) {
        return false;
      }
      get(in, b.flushBytes);
      p.blocks = std::move(b);
    }
  }
  // (all of it, and nothing after)
  return static_cast<bool>(in) && in.peek() == std::char_traits<char>::eof();
}

}  // namespace

bool writeSavedParts(const std::filesystem::path& dir, const SavedParts& p) {
  // (what no reader takes is not written: the sizes the fields say, a list
  // too long, a level with no pass done and no blocks)
  const std::size_t words = p.keyWords;
  if (p.keyWords == 0 || p.keyWords > 8 || p.end > 1 || p.passes == 0 ||
      p.passes > kSlideMaxParts || p.nextPass >= p.passes ||
      p.cuts.size() != std::size_t{p.passes - 1} * words || p.passSizes.size() != p.nextPass ||
      (!p.met.empty() && p.met.size() != words) || p.cur.size() > kMaxPartName ||
      !namedSetsFit(p.parts) || (p.nextPass == 0 && (!p.blocks || !p.parts.empty()))) {
    return false;
  }
  if (p.blocks && ((!p.blocks->next.empty() && p.blocks->next.size() != words) ||
                   p.blocks->done > p.blocks->of || !namedSetsFit(p.blocks->runs) ||
                   !namedSetsFit(p.blocks->oneWay))) {
    return false;
  }
  std::ostringstream body;
  body.write(kPartsMagic.data(), kPartsMagic.size());
  put(body, p.problemKey);
  put(body, p.searchKey);
  put(body, static_cast<std::uint32_t>(p.keyWords));
  put(body, static_cast<std::uint32_t>(p.end));
  put(body, static_cast<std::uint32_t>(p.depth));
  put(body, static_cast<std::uint32_t>(p.passes));
  put(body, static_cast<std::uint32_t>(p.nextPass));
  putString(body, p.cur);
  put(body, p.curBytes);
  put(body, p.curKeys);
  put(body, p.counted);
  put(body, p.oneWayReached);
  put(body, p.oneWayNew);
  put(body, p.edgeRepeats);
  put(body, static_cast<std::uint8_t>(p.met.empty() ? 0 : 1));
  for (const std::uint64_t w : p.met) {
    put(body, w);
  }
  for (const std::uint64_t w : p.cuts) {
    put(body, w);
  }
  for (const std::uint64_t size : p.passSizes) {
    put(body, size);
  }
  putNamedSets(body, p.parts);
  // (version 2's own, from here)
  put(body, static_cast<std::uint32_t>(p.otherDepth.value_or(0)));
  put(body, static_cast<std::uint8_t>(p.blocks ? 1 : 0));
  if (p.blocks) {
    const SavedBlocks& b = *p.blocks;
    put(body, b.done);
    put(body, b.of);
    put(body, b.keys);
    put(body, static_cast<std::uint8_t>(b.next.empty() ? 0 : 1));
    for (const std::uint64_t w : b.next) {
      put(body, w);
    }
    putNamedSets(body, b.runs);
    putNamedSets(body, b.oneWay);
    put(body, b.flushBytes);
  }
  const std::string bytes = std::move(body).str();
  const std::uint64_t sum = partsSum(bytes);
  const Result<void> written = io::writeFileStreamed(dir / kPartsFile, [&](std::ostream& out) {
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    put(out, sum);
    return static_cast<bool>(out);
  });
  return written.has_value();
}

bool readSavedParts(const std::filesystem::path& dir, SavedParts& p) {
  const std::filesystem::path file = dir / kPartsFile;
  std::error_code ec;
  const std::uintmax_t size = std::filesystem::file_size(file, ec);
  if (ec || size < kPartsMagic.size() || size > kMaxPartsBytes) {
    return false;
  }
  std::string bytes(static_cast<std::size_t>(size), '\0');
  {
    std::ifstream in(file, std::ios::binary);
    in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (!in) {
      return false;
    }
  }
  const std::string_view all(bytes);
  const std::string_view magic = all.substr(0, kPartsMagic.size());
  unsigned int version = 0;
  std::string_view fields = all.substr(kPartsMagic.size());
  if (magic == std::string_view(kPartsMagic1.data(), kPartsMagic1.size())) {
    version = 1;
  } else if (magic == std::string_view(kPartsMagic.data(), kPartsMagic.size())) {
    // the bytes are whole: the checksum they end in is theirs
    version = 2;
    std::uint64_t sum = 0;
    if (fields.size() < sizeof(sum)) {
      return false;
    }
    fields.remove_suffix(sizeof(sum));
    std::memcpy(&sum, all.data() + all.size() - sizeof(sum), sizeof(sum));
    if (sum != partsSum(all.substr(0, all.size() - sizeof(sum)))) {
      return false;
    }
  } else {
    // (not a sidecar, or a later version's)
    return false;
  }
  std::istringstream in{std::string(fields)};
  return getSavedParts(in, version, p);
}

namespace {

// The files of `dir` that go with its kPartsFile (dropSavedParts): the
// parts and runs it names, each a name with no folder in it, that state.bin
// does not name. None where either does not read.
std::vector<std::filesystem::path> savedPartsFiles(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> files;
  SavedParts p;
  SavedSearch st;
  if (!readSavedParts(dir, p) || !readState(dir, st, true)) {
    return files;
  }
  std::set<std::string> named;
  for (const SavedSide& s : st.side) {
    named.insert({s.prev, s.cur});
    for (const auto& level : s.stored) {
      named.insert(level.second);
    }
    for (const auto& level : s.wall) {
      named.insert(level.second);
    }
  }
  named.insert(st.visitedSets.begin(), st.visitedSets.end());
  named.insert(st.goalVisitedSets.begin(), st.goalVisitedSets.end());
  std::vector<const NamedSets*> lists = {&p.parts};
  if (p.blocks) {
    lists.push_back(&p.blocks->runs);
    lists.push_back(&p.blocks->oneWay);
  }
  std::set<std::string> seen;
  for (const NamedSets* list : lists) {
    for (const auto& [name, keys] : *list) {
      const std::filesystem::path file(name);
      if (!name.empty() && file.filename() == file && file.extension() == ".keys" &&
          !named.contains(name) && seen.insert(name).second) {
        files.push_back(dir / file);
      }
    }
  }
  return files;
}

}  // namespace

void dropSavedParts(const std::filesystem::path& dir) {
  // (read while the sidecar is there; it goes first, so that none is ever
  // left naming files that are gone)
  const std::vector<std::filesystem::path> files = savedPartsFiles(dir);
  std::error_code ec;
  std::filesystem::remove(dir / kPartsFile, ec);
  for (const std::filesystem::path& file : files) {
    std::filesystem::remove(file, ec);
  }
}

std::uint64_t savedPartsBytes(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> files = savedPartsFiles(dir);
  files.push_back(dir / kPartsFile);
  std::uint64_t bytes = 0;
  for (const std::filesystem::path& file : files) {
    std::error_code ec;
    const std::filesystem::directory_entry e(file, ec);
    // (a file with another name as well frees nothing)
    if (ec || !e.is_regular_file(ec) || e.is_symlink(ec) || e.hard_link_count(ec) != 1 || ec) {
      continue;
    }
    const std::uintmax_t n = e.file_size(ec);
    bytes += ec ? 0 : n;
  }
  return bytes;
}

void removeSavedParts(const std::filesystem::path& dir) {
  std::error_code ec;
  if (std::filesystem::remove(dir / kPartsFile, ec) && !ec) {
    // (on the disk before a file it named goes: a power cut after that
    // must not bring it back beside files that are gone)
    io::syncFolder(dir);
  }
}

std::filesystem::path storedPath(const std::filesystem::path& dir, const SavedSearch& st, int side,
                                 std::size_t i) {
  const SavedSide& s = st.side[side];
  return placed(dir, st, s.stored[i].second, i < s.storedAt.size() ? s.storedAt[i] : 0);
}

std::filesystem::path levelPath(const std::filesystem::path& dir, const SavedSearch& st, int side,
                                SavedLevel which) {
  const SavedSide& s = st.side[side];
  return which == SavedLevel::Prev ? placed(dir, st, s.prev, s.prevAt)
                                   : placed(dir, st, s.cur, s.curAt);
}

std::vector<std::filesystem::path> offloadFoldersOf(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> out;
  SavedSearch st;
  // (or of a search whose deletion was cut short: removeSearchFolder)
  if (readState(dir, st, true) || readStateFile(dir / kStateDeleting, dir, st, true)) {
    for (const std::string& d : st.offloadDirs) {
      out.emplace_back(d);
    }
  }
  return out;
}

bool removeSearchFolder(const std::filesystem::path& dir, bool onlyRenamed) {
  std::error_code ec;
  // (read before the state is renamed: that of a deletion cut short too)
  const std::vector<std::filesystem::path> away = offloadFoldersOf(dir);
  // No saved search from here on, at one stroke: whoever reads the folder
  // finds no state.bin, as in a folder whose search never saved itself.
  const std::filesystem::path state = dir / "state.bin";
  std::filesystem::rename(state, dir / kStateDeleting, ec);
  if (ec) {
    // No state.bin to rename (such a folder, or a deletion carried on), or
    // one that cannot be renamed: its folder would be left a saved search
    // whose state names files that are gone.
    std::error_code look;
    const std::filesystem::file_status there = std::filesystem::symlink_status(state, look);
    if (onlyRenamed && (std::filesystem::exists(there) || !std::filesystem::status_known(there))) {
      return false;
    }
  } else {
    // (the rename on the disk before any file goes: a power cut after it
    // must not bring state.bin back beside files that are gone)
    io::syncFolder(dir);
  }
  for (const std::filesystem::path& d : away) {
    // (readStateFile took only folders of the search's own name)
    std::filesystem::remove_all(d, ec);
  }
  // the renamed state last, once nothing else is left: until then a
  // deletion carried on finds the folders above by it, and the folder is
  // known for what it is (cutShortFolders)
  std::vector<std::filesystem::path> rest;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    if (e.path().filename() != kStateDeleting) {
      rest.push_back(e.path());
    }
  }
  bool all = true;
  for (const std::filesystem::path& p : rest) {
    std::error_code gone;
    std::filesystem::remove_all(p, gone);
    all = all && !gone && !std::filesystem::exists(p, gone);
  }
  if (all) {
    std::filesystem::remove_all(dir, ec);
  }
  return true;
}

namespace {

// The bytes the files of a folder take that have no other name: what
// deleting the folder frees (sharedFileBytes: the others). Nothing when a
// stop was asked for before they were all looked at.
std::optional<std::uint64_t> ownFileBytes(const std::filesystem::path& dir, const StopToken& stop) {
  std::uint64_t bytes = 0;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    if (stop.stopRequested()) {
      return std::nullopt;
    }
    std::error_code fileEc;
    if (e.is_regular_file(fileEc) && e.hard_link_count(fileEc) == 1 && !fileEc) {
      const std::uintmax_t n = e.file_size(fileEc);
      bytes += fileEc ? 0 : n;
    }
  }
  return bytes;
}

// How many entries a folder holds (0 when it is not there), the state of a
// search being deleted aside (kStateDeleting: it goes last).
std::size_t entriesIn(const std::filesystem::path& dir) {
  std::size_t n = 0;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    n += e.path().filename() != kStateDeleting ? 1 : 0;
  }
  return n;
}

// How a state file read (stateRead).
enum class StateRead : std::uint8_t {
  Ok,
  // no file of that name
  Missing,
  // there, and not read for an error of the disk (`why`): nothing is known
  // of what it holds
  Unread,
  // read to its end, and no state this version knows
  Damaged,
};

// Reads the state file `file` of the search folder `dir` (readStateFile),
// and where that fails says which way: a file that is not there, one the
// disk would not give (it could not be looked at or opened, or fewer bytes
// came than it has), or one whose bytes are no state. Only the last says
// what the folder holds.
StateRead stateRead(const std::filesystem::path& file, const std::filesystem::path& dir,
                    SavedSearch& st, std::string& why) {
  std::error_code ec;
  const std::filesystem::file_status status = std::filesystem::status(file, ec);
  if (!std::filesystem::status_known(status)) {
    why = ec.message();
    return StateRead::Unread;
  }
  if (!std::filesystem::exists(status)) {
    return StateRead::Missing;
  }
  if (readStateFile(file, dir, st, true)) {
    return StateRead::Ok;
  }
  if (!std::filesystem::is_regular_file(status)) {
    // (a folder of that name, say: nothing to read)
    return StateRead::Damaged;
  }
  std::ifstream in(file, std::ios::binary);
  if (!in.is_open()) {
    why = "it could not be opened";
    return StateRead::Unread;
  }
  std::uintmax_t read = 0;
  std::array<char, 4096> block{};
  while (in) {
    in.read(block.data(), static_cast<std::streamsize>(block.size()));
    read += static_cast<std::uintmax_t>(in.gcount());
  }
  const std::uintmax_t size = std::filesystem::file_size(file, ec);
  if (ec || read != size) {
    why = ec ? ec.message() : std::string("it could not be read to its end");
    return StateRead::Unread;
  }
  return StateRead::Damaged;
}

}  // namespace

SourceFreed freeSavedSource(const std::filesystem::path& dir, std::uint64_t problemKey,
                            const SavedSource& source, const StopToken& stop,
                            const std::function<void(std::uint64_t)>& begun) {
  SourceFreed out;
  out.dir = dir;
  if (!source.toFree) {
    return out;
  }
  const auto ended = [&](SourceEnd end, std::string why) {
    out.end = end;
    out.why = std::move(why);
    return out;
  };
  std::error_code ec;
  const std::filesystem::file_status folder = std::filesystem::status(dir, ec);
  if (!std::filesystem::status_known(folder)) {
    return ended(SourceEnd::Later, "its folder could not be looked at (" + ec.message() + ")");
  }
  if (!std::filesystem::is_directory(folder)) {
    // deleted already (by a run killed before its state said so: what that
    // deletion freed is in the record), or by hand
    out.bytes = std::filesystem::exists(folder) ? 0 : source.bytes;
    return out;
  }
  // What is there: the saved search as it was when the search was made
  // from it, or what a deletion of it cut short left (its state renamed).
  SavedSearch st;
  std::string unread;
  bool cutShort = false;
  switch (stateRead(dir / "state.bin", dir, st, unread)) {
    case StateRead::Ok:
      break;
    case StateRead::Unread:
      return ended(SourceEnd::Later, "its state.bin could not be read (" + unread + ")");
    case StateRead::Damaged:
      return ended(SourceEnd::Kept,
                   "its state.bin is damaged, or of a version this one does not read");
    case StateRead::Missing:
      switch (stateRead(dir / kStateDeleting, dir, st, unread)) {
        case StateRead::Ok:
          cutShort = true;
          break;
        case StateRead::Unread:
          return ended(SourceEnd::Later,
                       "it holds no state.bin, and what is left of one could not be read (" +
                           unread + ")");
        case StateRead::Damaged:
          return ended(SourceEnd::Kept,
                       "it holds no state.bin, and what is left of one is damaged");
        case StateRead::Missing:
          // an empty folder is nothing to keep (the last step of a deletion
          // cut short): it goes, and only when it is empty
          if (std::filesystem::is_empty(dir, ec) && !ec && std::filesystem::remove(dir, ec) &&
              !ec) {
            out.bytes = source.bytes;
            return out;
          }
          return ended(SourceEnd::Kept, "it holds no saved search: there is no state.bin in it");
      }
      break;
  }
  if (st.problemKey != problemKey || st.searchKey != source.searchKey) {
    return ended(SourceEnd::Kept, "it holds the saved search of another problem or start");
  }
  if (source.window == 0 && (st.met || st.window != 0)) {
    return ended(SourceEnd::Kept,
                 "the search in it keeps a window of levels: it is not one that keeps every level");
  }
  // (a search with a window of levels the search was made from: stage 5)
  if (st.met) {
    return ended(SourceEnd::Kept, "the two ends of the search in it have met since");
  }
  if (st.window != source.window) {
    return ended(SourceEnd::Kept,
                 "the search in it keeps " +
                     (st.window == 0 ? std::string("every level")
                                     : "a window of " + std::to_string(st.window) + " levels") +
                     ", not the window of " + std::to_string(source.window) +
                     " the search was made from");
  }
  if (st.side[0].depth != source.depth[0] || st.side[1].depth != source.depth[1] ||
      st.visited != source.visited) {
    return ended(SourceEnd::Kept,
                 "the search in it is not as it was when the search was made from it (then " +
                     std::to_string(source.depth[0]) + " + " + std::to_string(source.depth[1]) +
                     " moves deep with " + std::to_string(source.visited) +
                     " arrangements visited, now " + std::to_string(st.side[0].depth) + " + " +
                     std::to_string(st.side[1].depth) + " with " + std::to_string(st.visited) +
                     "): it was carried on since");
  }
  // its bytes, counted first: its own folder's, and its folders' in offload
  // folders (a file with another name, a link a search with a window holds,
  // is not freed)
  std::vector<std::filesystem::path> folders{dir};
  // (a folder there that cannot be found, a drive or share not connected,
  // keeps what it holds: told, and not waited for)
  std::string unfound;
  for (const std::string& d : st.offloadDirs) {
    folders.emplace_back(d);
    if (!std::filesystem::is_directory(d, ec)) {
      unfound += (unfound.empty() ? "" : ", ") + d;
    }
  }
  // (nothing when a stop is asked for meanwhile: a share that answers
  // slowly must not hold a pause up for a number)
  const auto held = [&](const StopToken& until) -> std::optional<std::uint64_t> {
    std::uint64_t bytes = 0;
    for (const std::filesystem::path& f : folders) {
      const std::optional<std::uint64_t> own = ownFileBytes(f, until);
      if (!own) {
        return std::nullopt;
      }
      bytes += *own;
    }
    return bytes;
  };
  const std::optional<std::uint64_t> before = stop.stopRequested() ? std::nullopt : held(stop);
  if (!before) {
    return ended(SourceEnd::Held, "");
  }
  // What the whole of it takes: counted now while it is whole, and told for
  // the caller's state to hold before anything goes; of a deletion carried
  // on, as the run that began it counted it (a state from before the count
  // was kept has none: what is left then).
  const std::uint64_t total = cutShort && source.bytes != 0 ? source.bytes : *before;
  const bool tells = !cutShort && begun;
  if (tells && total != source.bytes) {
    begun(total);
  }
  // The last look at the stop, right before the stroke that makes it no
  // saved search: one asked for while its state was read and its bytes
  // counted leaves it as it was.
  const bool stopped = stop.stopRequested();
  if (stopped || !removeSearchFolder(dir, true)) {
    if (tells) {
      // not begun after all
      begun(0);
    }
    return stopped ? ended(SourceEnd::Held, "")
                   : ended(SourceEnd::Later,
                           "its state.bin could not be renamed, which begins the deletion");
  }
  std::size_t left = 0;
  for (const std::filesystem::path& f : folders) {
    left += entriesIn(f);
  }
  const std::uint64_t after = left == 0 ? 0 : held(StopToken()).value_or(0);
  if (std::filesystem::exists(dir, ec) || left != 0) {
    out.bytes = total - std::min(total, after);
    return ended(SourceEnd::Left,
                 left == 0 ? std::string("its folder could not be deleted")
                           : std::to_string(left) + (left == 1 ? " file of it" : " files of it") +
                                 " could not be deleted");
  }
  out.end = SourceEnd::Deleted;
  out.bytes = total;
  if (!unfound.empty()) {
    out.why = "its levels in the offload folder " + unfound +
              " could not be found there (a drive or network share that is not connected?) and "
              "are left there";
  }
  return out;
}

bool savedSourceThere(const std::filesystem::path& dir, std::uint64_t problemKey,
                      const SavedSource& source) {
  SavedSearch st;
  return source.toFree && readState(dir, st, true) && st.problemKey == problemKey &&
         st.searchKey == source.searchKey && !st.met && st.window == source.window;
}

SourceEnd freeSourceTold(SlideSearch& search, std::uint64_t problemKey,
                         const std::filesystem::path& here, SavedSource source, SourceDone done,
                         SourceTries& tries, const StopToken& stop,
                         const std::function<void(const SavedSource&)>& record) {
  const std::string dir = SearchFolder(search.workDir, source.searchKey).place().string();
  const auto tell = [&](LogLevel level, const std::string& text) {
    if (search.onLog) {
      search.onLog(level, text);
    }
  };
  // why the search no longer needs it: as a reason, and as the deletion's
  // line ends
  const char* since = done == SourceDone::Levels ? "each of its ends has made a level since"
                      : done == SourceDone::Path
                          ? "its two ends met, and the path through the arrangement they met at is "
                            "whole"
                          : "its two ends met, and a half of the path stopped for the disk, which "
                            "the saved search's files are given up for";
  const char* having = done == SourceDone::Levels
                           ? "each of its ends having made its first level since."
                       : done == SourceDone::Path
                           ? "the path through the arrangement its two ends met at being whole."
                           : "its two ends having met and a half of the path having stopped for "
                             "the disk.";
  // (a search that is over at its path does not try again)
  const char* again = done == SourceDone::Path
                          ? " The search is over and does not try again: what is left there goes "
                            "with the problem's saved searches, or by hand."
                          : " The search tries again as it goes on.";
  if (!tries.leftTold && !tries.laterTold) {
    tell(LogLevel::Debug, "The search in " + here.string() +
                              " no longer needs the saved search in " + dir +
                              " that it was made from (" + since +
                              "), and its state on the disk says so.");
  }
  const auto stopHeld = [&] {
    tell(LogLevel::Debug,
         "A stop was asked for: the saved search in " + dir + " is left as it is for now.");
    return SourceEnd::Held;
  };
  if (stop.stopRequested()) {
    return stopHeld();
  }
  const SourceFreed freed =
      freeSavedSource(dir, problemKey, source, stop, [&](std::uint64_t bytes) {
        // in the search's state first, then told (a run killed from here on
        // finds the count there)
        SavedSource counted = source;
        counted.bytes = bytes;
        record(counted);
        if (bytes != 0) {
          tell(LogLevel::Debug, "The saved search in " + dir +
                                    " is still the one the search was made from, " +
                                    std::to_string(bytes) +
                                    " bytes in files of its own: its deletion begins.");
        }
      });
  SlideFreed told;
  told.folder = dir;
  told.bytes = freed.bytes;
  told.why = freed.why;
  told.window = source.window;
  // (the later relaxed switch's source keeps its window's levels alone)
  const std::string kept =
      source.window == 0 ? std::string("which kept every level")
                         : "which kept only its newest " + std::to_string(source.window) +
                               " levels at each end";
  switch (freed.end) {
    case SourceEnd::Held:
      return stopHeld();
    case SourceEnd::Gone:
      if (freed.bytes == 0) {
        tell(LogLevel::Debug, "The saved search this search was made from is not in " + dir +
                                  " any more: nothing is deleted.");
        return SourceEnd::Gone;
      }
      // a run before this one deleted it to its end and was over (killed)
      // before the search's state said so: told now, once
      told.deleted = true;
      tell(LogLevel::Info, "The saved search in " + dir + ", " + kept + ", is deleted (" +
                               bytesText(freed.bytes) + " freed): the search made from it in " +
                               here.string() + " no longer needs it, " + having +
                               " A run before this one deleted it, and ended before the search's "
                               "state said so.");
      break;
    case SourceEnd::Kept:
      tell(LogLevel::Warning,
           "The search in " + here.string() +
               " no longer needs the saved search it was made from, but what is in " + dir +
               " is not deleted: " + freed.why + ". It is kept as it is.");
      break;
    case SourceEnd::Later:
      if (tries.laterTold) {
        return SourceEnd::Later;
      }
      tries.laterTold = true;
      tell(LogLevel::Warning,
           "The search in " + here.string() +
               " no longer needs the saved search it was made from, but what is in " + dir +
               " is not deleted for now: " + freed.why + ". It is left as it is." + again);
      break;
    case SourceEnd::Left:
      if (tries.leftTold) {
        return SourceEnd::Left;
      }
      tries.leftTold = true;
      told.left = true;
      tell(LogLevel::Warning,
           "The saved search in " + dir + ", which the search in " + here.string() +
               " was made from and no longer needs, is deleted but for what could not be: " +
               freed.why + " (" + bytesText(freed.bytes) + " freed so far)." + again);
      break;
    case SourceEnd::Deleted:
      told.deleted = true;
      // (levels of it in an offload folder that is not connected stay there)
      tell(LogLevel::Info, "The saved search in " + dir + ", " + kept + ", is deleted (" +
                               bytesText(freed.bytes) + " freed): the search made from it in " +
                               here.string() + " no longer needs it, " + having +
                               (freed.why.empty() ? std::string() : " But " + freed.why + "."));
      break;
  }
  search.freed = told;
  if (search.onFreed) {
    search.onFreed(told);
  }
  return freed.end;
}

std::vector<std::filesystem::path> cutShortFolders(const std::filesystem::path& workDir,
                                                   std::uint64_t problemKey) {
  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(workDir, ec)) {
    if (!e.is_directory(ec) || !e.path().filename().string().starts_with("slide-")) {
      continue;
    }
    SavedSearch st;
    if (!std::filesystem::exists(e.path() / "state.bin", ec) && !ec &&
        readStateFile(e.path() / kStateDeleting, e.path(), st, false) &&
        st.problemKey == problemKey) {
      out.push_back(e.path());
    }
  }
  std::ranges::sort(out);
  return out;
}

namespace {

// The files of the saved search in `full` that plan.cut does not name, with
// the bytes deleting each frees on the disk of `full` (WindowPlan): in its
// folder every file but its state.bin and the levels named there (never a
// folder); in its folders in offload folders the files the search writes
// there (isOffloadName) but the levels named there. A file with another
// name (a link a search made from it holds) frees nothing; an offload
// folder on another disk frees that disk (cutAwayBytes), and one that
// cannot be found holds nothing to delete for now. The oldest names first,
// so that a stop among them leaves the newest.
void cutFilesOf(const std::filesystem::path& full, WindowPlan& plan) {
  const SavedSearch& cut = plan.cut;
  const std::size_t dirs = cut.offloadDirs.size();
  // the names each folder keeps: 0 the search's own, k the offload folder k
  std::vector<std::set<std::string>> keep(dirs + 1);
  keep[0].insert("state.bin");
  const auto kept = [&](const std::string& name, std::uint32_t at) {
    if (!name.empty()) {
      keep[at <= dirs ? at : 0].insert(name);
    }
  };
  for (const SavedSide& s : cut.side) {
    kept(s.prev, s.prevAt);
    kept(s.cur, s.curAt);
    for (std::size_t k = 0; k < s.stored.size(); k++) {
      kept(s.stored[k].second, k < s.storedAt.size() ? s.storedAt[k] : 0);
    }
  }
  // (what a file frees: its bytes where no other name holds them)
  const auto freed = [](const std::filesystem::directory_entry& e) -> std::uint64_t {
    std::error_code ec;
    if (!e.is_regular_file(ec) || e.is_symlink(ec) || e.hard_link_count(ec) != 1 || ec) {
      return 0;
    }
    const std::uintmax_t n = e.file_size(ec);
    return ec ? 0 : n;
  };
  std::vector<CutFile> files;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(full, ec)) {
    std::error_code look;
    const std::filesystem::file_status there = e.symlink_status(look);
    if (keep[0].contains(e.path().filename().string()) || std::filesystem::is_directory(there)) {
      continue;
    }
    const std::uint64_t bytes = freed(e);
    plan.cutBytes += bytes;
    files.push_back(CutFile{e.path(), bytes});
  }
  for (std::size_t k = 0; k < dirs; k++) {
    const std::filesystem::path away(cut.offloadDirs[k]);
    const bool sameOne = sameDisk(away, full).value_or(false);
    std::error_code awayEc;
    for (const auto& e : std::filesystem::directory_iterator(away, awayEc)) {
      const std::string name = e.path().filename().string();
      std::error_code look;
      if (!isOffloadName(name) || keep[k + 1].contains(name) || !e.is_regular_file(look)) {
        continue;
      }
      const std::uint64_t bytes = freed(e);
      (sameOne ? plan.cutBytes : plan.cutAwayBytes) += bytes;
      files.push_back(CutFile{e.path(), sameOne ? bytes : 0});
    }
  }
  std::ranges::sort(files, [](const CutFile& a, const CutFile& b) {
    return a.file.filename() != b.file.filename() ? a.file.filename() < b.file.filename()
                                                  : a.file < b.file;
  });
  plan.cutFiles = std::move(files);
}

}  // namespace

Result<WindowPlan> planWindow(const std::filesystem::path& full, unsigned int window,
                              unsigned int wallLevels, std::uint64_t problemKey,
                              std::uint64_t fullKey, std::uint64_t windowKey, bool fromWindow) {
  const auto refuse = [&](const std::string& why) {
    return fail(Errc::InvalidArgument, "the saved search in " + full.string() + " " + why);
  };
  SL_ASSERT(window >= kSlideMinWindow);
  // (a search with a window is carried on only as the relaxed puzzle's)
  SL_ASSERT(!fromWindow || wallLevels != 0);
  SavedSearch st;
  if (!readState(full, st, true)) {
    return refuse("could not be read: its state.bin is missing, damaged, or of another version");
  }
  if (st.problemKey != problemKey || st.searchKey != fullKey) {
    return refuse("is the saved search of another problem or start");
  }
  if (fromWindow) {
    // a search with a window of levels, not met, not carried on as the
    // relaxed puzzle's: its window's levels are all there is to take
    if (st.met) {
      return refuse("has met its two ends: there is nothing left to carry on");
    }
    if (st.window == 0) {
      return refuse("keeps every level: it is not one with a window of levels");
    }
    if (anyCut(st)) {
      return refuse("is carried on as the relaxed puzzle's already");
    }
  } else if (st.met || st.window != 0) {
    return refuse("keeps a window of levels already");
  }
  if (!st.nested) {
    return refuse("was searched without nested slides");
  }
  // (with nested slides every level is kept, one apart)
  if (!st.bidirectional || st.interval != 1) {
    return refuse("was searched from the start alone, so it has no goal end to carry on");
  }

  // Each end's newest `window` levels: the newest two as they are, the
  // ones before them from the levels it keeps for tracing the path back
  // (every level but the newest two, from the first). With a wall, the
  // levels below those too, to `wallLevels` in all.
  WindowPlan plan;
  SavedSearch& w = plan.state;
  w.problemKey = problemKey;
  w.searchKey = windowKey;
  w.visited = st.visited;
  w.oneWayRepeats = st.oneWayRepeats;
  w.interval = 1;
  w.fileNumber = st.fileNumber;
  w.nested = true;
  w.bidirectional = true;
  w.window = window;
  // (the search that kept every level looked its repeats up in all of
  // them: none was found at the edge of a window; one with a window carries
  // its count on, as it does the arrangements visited)
  w.windowEdgeRepeats = fromWindow ? st.windowEdgeRepeats : 0;
  plan.sourceWindow = fromWindow ? st.window : 0;
  // each level's file where it is: in the folder, or one the search moved
  // to the offload folder (decision 0050), taken from there
  const auto take = [&](int side, unsigned int level, const std::string& name,
                        const std::filesystem::path& from, bool wall) {
    // (a file two levels name is taken once)
    if (std::ranges::none_of(plan.levels, [&](const WindowLevel& l) { return l.name == name; })) {
      plan.levels.push_back(WindowLevel{side, level, name, from, 0, wall});
    }
  };
  for (int i = 0; i < 2; i++) {
    const SavedSide& s = st.side[i];
    const std::string end = i == 0 ? "the start end" : "the goal end";
    SavedSide& to = w.side[i];
    to.depth = s.depth;
    if (s.cur.empty() || (s.depth >= 1) == s.prev.empty()) {
      return refuse("names no newest level of " + end);
    }
    to.cur = s.cur;
    to.prev = s.prev;
    // carried on as the relaxed puzzle's from here: the end's cut
    to.carriedFrom = wallLevels != 0 ? s.depth : 0;
    w.carriedVisited = wallLevels != 0 ? st.visited : 0;
    const unsigned int taken = std::max(window, wallLevels);
    const unsigned int from = s.depth + 1 > taken ? s.depth + 1 - taken : 0;
    for (unsigned int level = from; level + 2 <= s.depth; level++) {
      const auto it = std::ranges::find_if(
          s.stored, [&](const std::pair<unsigned int, std::string>& e) { return e.first == level; });
      if (it == s.stored.end() || it->second.empty()) {
        return refuse("does not keep level " + std::to_string(level) + " of " + end + " (" +
                      std::to_string(s.depth) + " moves deep)" +
                      (st.cutForSwitch ? ": it was cut to free its disk for a switch that takes "
                                         "fewer levels"
                                       : ""));
      }
      // below the window: a level of the wall
      const bool wall = level + window <= s.depth;
      (wall ? to.wall : to.stored).emplace_back(level, it->second);
      take(i, level, it->second,
           storedPath(full, st, i, static_cast<std::size_t>(it - s.stored.begin())), wall);
    }
    if (!s.prev.empty()) {
      take(i, s.depth - 1, s.prev, levelPath(full, st, i, SavedLevel::Prev), false);
    }
    take(i, s.depth, s.cur, levelPath(full, st, i, SavedLevel::Cur), false);
  }
  // the oldest first: by how far below its end's newest level, the start
  // end's before the goal end's (a stop then loses the least work)
  std::ranges::stable_sort(plan.levels, [&](const WindowLevel& a, const WindowLevel& b) {
    const unsigned int ageA = st.side[a.side].depth - a.level;
    const unsigned int ageB = st.side[b.side].depth - b.level;
    return ageA != ageB ? ageA > ageB : a.side < b.side;
  });
  // A level's name is a file's in the search's own folder, as every search
  // writes it: one with a folder in it (a damaged state) could make the
  // file written under that name in the new folder a file of another, of
  // the saved search itself.
  for (const WindowLevel& level : plan.levels) {
    const std::filesystem::path name(level.name);
    if (name.filename() != name || name == "." || name == "..") {
      return refuse("names a level, " + level.name + ", that is no file of its own folder");
    }
  }
  // the levels' files as they are: all there, and how much they take
  std::error_code ec;
  for (WindowLevel& level : plan.levels) {
    if (!std::filesystem::is_regular_file(level.from, ec)) {
      return fail(Errc::IoError, level.from.string() + ", a level the search names, is missing");
    }
    const std::uintmax_t bytes = std::filesystem::file_size(level.from, ec);
    if (ec) {
      return fail(Errc::IoError, level.from.string() + " could not be read: " + ec.message());
    }
    level.bytes = bytes;
    plan.bytes += bytes;
    plan.largest = std::max<std::uint64_t>(plan.largest, bytes);
  }
  // What Free Disk and Continue would delete first: what the cut state does
  // not name (a state cut before is never cut again: only what it does not
  // name is left to delete). A search with a window is never cut: it keeps
  // nothing the switch does not take.
  if (!fromWindow) {
    plan.cut = st.cutForSwitch ? st : cutStateOf(st, plan.levels);
    cutFilesOf(full, plan);
  }
  return plan;
}

SavedSearch cutStateOf(const SavedSearch& st, const std::vector<WindowLevel>& levels) {
  SavedSearch out = st;
  out.cutForSwitch = true;
  out.visitedSets.clear();
  out.goalVisitedSets.clear();
  for (SavedSide& s : out.side) {
    std::vector<std::pair<unsigned int, std::string>> stored;
    std::vector<std::uint32_t> at;
    for (std::size_t k = 0; k < s.stored.size(); k++) {
      // (a level's file is taken once, whichever end names it first)
      if (std::ranges::any_of(levels,
                              [&](const WindowLevel& l) { return l.name == s.stored[k].second; })) {
        stored.push_back(s.stored[k]);
        at.push_back(k < s.storedAt.size() ? s.storedAt[k] : 0);
      }
    }
    s.stored = std::move(stored);
    s.storedAt = s.storedAt.empty() ? std::vector<std::uint32_t>{} : std::move(at);
  }
  return out;
}

SwitchCut cutForSwitch(const std::filesystem::path& full, const WindowPlan& plan,
                       const StopToken& stop, const std::function<void(SlideCutStep)>& step) {
  SwitchCut out;
  const auto tell = [&](SlideCutStep s) {
    if (step) {
      step(s);
    }
  };
  SavedSearch now;
  if (!readState(full, now, false) || !now.cutForSwitch) {
    tell(SlideCutStep::Checked);
    // the last look at the stop before the stroke that makes it a cut search
    if (stop.stopRequested()) {
      out.stopped = true;
      return out;
    }
    // (written beside, synced, then put in place with the folder synced:
    // from here on, and only from here, it is a cut search)
    if (!writeState(full, plan.cut)) {
      out.why = "its state.bin could not be written again as the state of a search cut for the "
                "switch";
      return out;
    }
    out.written = true;
    tell(SlideCutStep::Written);
  }
  for (std::size_t k = 0; k < plan.cutFiles.size(); k++) {
    const CutFile& f = plan.cutFiles[k];
    tell(SlideCutStep::Deleting);
    if (stop.stopRequested()) {
      out.stopped = true;
      return out;
    }
    std::error_code ec;
    const bool removed = std::filesystem::remove(f.file, ec);
    if (ec) {
      std::error_code look;
      if (std::filesystem::exists(std::filesystem::symlink_status(f.file, look))) {
        if (out.left++ == 0) {
          out.why = f.file.string() + " could not be deleted: " + ec.message();
        }
        continue;
      }
    }
    out.deleted += removed ? 1 : 0;
    out.freed += removed ? f.bytes : 0;
  }
  tell(SlideCutStep::Deleted);
  return out;
}

std::filesystem::path makingFolderOf(const std::filesystem::path& windowed) {
  std::filesystem::path making = windowed;
  making += ".making";
  return making;
}

std::uint64_t leftoverMakingBytes(const std::filesystem::path& windowed) {
  const std::filesystem::path making = makingFolderOf(windowed);
  std::error_code ec;
  // (a link under that name is removed as a link: nothing behind it goes)
  if (!std::filesystem::is_directory(std::filesystem::symlink_status(making, ec)) || ec) {
    return 0;
  }
  std::uint64_t bytes = 0;
  for (std::filesystem::recursive_directory_iterator
           it(making, std::filesystem::directory_options::skip_permission_denied, ec),
       end;
       !ec && it != end; it.increment(ec)) {
    std::error_code fileEc;
    // a file with one name: removing a link to another folder's file frees
    // nothing (a linked switch cut short)
    if (it->is_regular_file(fileEc) && !it->is_symlink(fileEc) &&
        it->hard_link_count(fileEc) == 1 && !fileEc) {
      const std::uintmax_t n = it->file_size(fileEc);
      bytes += fileEc ? 0 : n;
    }
  }
  return bytes;
}

Result<WindowConversion> convertToWindow(const std::filesystem::path& full,
                                         const std::filesystem::path& windowed,
                                         unsigned int window, std::uint64_t problemKey,
                                         std::uint64_t fullKey, std::uint64_t windowKey,
                                         bool copy, const LevelRecode& recode,
                                         unsigned int wallLevels, bool freeFull,
                                         bool fromWindow) {
  // (a wall is of levels told in other keys: never of links or copies)
  SL_ASSERT(wallLevels == 0 || recode);
  std::error_code ec;
  if (std::filesystem::exists(windowed, ec) || ec) {
    return fail(Errc::IoError, "the folder " + windowed.string() + " is there already");
  }
  // Made under a name of its own and renamed into place once whole, so
  // that a search folder is never there half made (a run cut short leaves
  // only that, which no search takes for its own; one left so goes first:
  // what it takes is room for this one, leftoverMakingBytes).
  const std::filesystem::path making = makingFolderOf(windowed);
  std::filesystem::remove_all(making, ec);
  // What the saved search gives, nothing written yet.
  Result<WindowPlan> planned =
      planWindow(full, window, wallLevels, problemKey, fullKey, windowKey, fromWindow);
  if (!planned) {
    return std::unexpected(std::move(planned).error());
  }
  const WindowPlan& plan = *planned;
  WindowConversion out;
  out.depth[0] = plan.state.side[0].depth;
  out.depth[1] = plan.state.side[1].depth;
  out.carried = wallLevels != 0;
  if (recode && recode.room) {
    // written again they take disk of their own: is there room? (with what
    // goes below counted as free)
    if (const std::optional<std::string> no =
            recode.room(plan.bytes, plan.largest, freeFull ? savedPartsBytes(full) : 0)) {
      return fail(Errc::IoError, *no);
    }
  }
  // What a pause kept of the level it cut short in the saved search is its
  // own, and nothing read here: where the search made will delete the saved
  // one, it goes now, its disk this conversion's (a conversion refused
  // above leaves it; kept, the saved search keeps it to go on with).
  if (freeFull) {
    dropSavedParts(full);
  }
  // (only ever the folder being made: never anything of `full`)
  const auto undo = [&](const std::string& why, Errc code = Errc::IoError) {
    std::error_code ignored;
    std::filesystem::remove_all(making, ignored);
    return fail(code, why);
  };
  if (!std::filesystem::create_directories(making, ec) || ec) {
    return undo("the folder " + windowed.string() + " could not be made" +
                (ec ? ": " + ec.message() : std::string()));
  }
  std::size_t done = 0;
  for (const WindowLevel& level : plan.levels) {
    const std::filesystem::path& from = level.from;
    const std::filesystem::path to = making / level.name;
    out.wall += level.wall ? 1 : 0;
    if (recode) {
      // in the window search's keys: a file of its own
      if (recode.writing) {
        recode.writing(level, done, plan.levels.size());
      }
      const Result<RecodedLevel> written = recode.write(from, to);
      if (!written) {
        // (stopped: Errc::InvalidState, for the caller to tell from a failure)
        return undo(from.string() + " could not be written again in " + windowed.string() +
                        ": " + written.error().message,
                    written.error().code == Errc::InvalidState ? Errc::InvalidState
                                                               : Errc::IoError);
      }
      out.recoded++;
      out.recodedArrangements += written->arrangements;
      out.sourceArrangements += written->sourceArrangements;
      out.sourceBytes += level.bytes;
      out.files++;
      out.bytes += written->bytes;
      if (recode.wrote) {
        recode.wrote(level, *written, ++done, plan.levels.size());
      }
      continue;
    }
    // a link where the volume has them; a copy where it has not
    bool linked = false;
    if (!copy) {
      std::filesystem::create_hard_link(from, to, ec);
      linked = !ec;
    }
    if (!linked) {
      std::filesystem::copy_file(from, to, ec);
      if (ec) {
        return undo(from.string() + " could not be linked or copied into " + windowed.string() +
                    ": " + ec.message());
      }
      out.copied++;
    }
    out.files++;
    out.bytes += level.bytes;
  }
  // The saved search this one is made from, for it to delete once it no
  // longer needs it: named in its state from the first, with what that
  // search stands at now.
  SavedSearch state = plan.state;
  if (freeFull) {
    state.source = SavedSource{.toFree = true,
                               .searchKey = fullKey,
                               .depth = {plan.state.side[0].depth, plan.state.side[1].depth},
                               .visited = plan.state.visited,
                               .window = plan.sourceWindow};
  }
  if (!writeState(making, state)) {
    return undo("the state of the search with a window of levels could not be written in " +
                windowed.string());
  }
  std::filesystem::rename(making, windowed, ec);
  if (ec) {
    return undo("the folder " + windowed.string() + " could not be put in place: " + ec.message());
  }
  return out;
}

std::uint64_t sharedFileBytes(const std::filesystem::path& dir) {
  std::uint64_t bytes = 0;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    std::error_code fileEc;
    if (e.is_regular_file(fileEc) && e.hard_link_count(fileEc) > 1 && !fileEc) {
      const std::uintmax_t n = e.file_size(fileEc);
      bytes += fileEc ? 0 : n;
    }
  }
  return bytes;
}

}  // namespace sl::sliding::detail
