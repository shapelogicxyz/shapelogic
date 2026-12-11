// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// A saved slide search read back by its arrangements, the searches the
/// cases of a saved search taken up run (test_sliding_saved.cpp, groups P
/// and C of docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md), and group D's
/// harness (KeepWorkHarness, D.1): a search stopped inside a move's
/// expansion, carried on, and compared with the same search never stopped,
/// level for level (test_sliding_keepwork.cpp); and, of the run stopped,
/// what the pause kept of the pass it halted (D.2): the blocks expanded,
/// exactly; and what its save left of them in the search's folder (D.3):
/// the runs, named by the sidecar beside the state.

#include "../scratch_dir.h"
#include "slide_levels_test_helpers.h"
#include "sliding_test_helpers.h"

#include "shapelogic/base/stop.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/solve/slide_key.h"
#include "shapelogic/solve/slide_levels.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_container_properties.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sl::test {

// The arrangements of a key set's file, in order, as the bytes of its keys.
template <class Key>
std::string keyBytesOf(const std::filesystem::path& file) {
  levels::KeySet<Key> set;
  std::vector<Key> keys;
  const bool read = set.open(file) && set.load(keys);
  set.keepFile();
  INFO(file.string());
  REQUIRE(read);
  return {reinterpret_cast<const char*>(keys.data()), keys.size() * sizeof(Key)};
}

// The same of a search that ran in keys of `keyWidth` bits.
inline std::string keyBytesOf(const std::filesystem::path& file, unsigned int keyWidth) {
  switch (keyWidth) {
    case 64:
      return keyBytesOf<std::uint64_t>(file);
    case 128:
#ifdef __SIZEOF_INT128__
      return keyBytesOf<Wide>(file);
#else
      return keyBytesOf<BigKey<2>>(file);
#endif
    case 192:
      return keyBytesOf<BigKey<3>>(file);
    case 256:
      return keyBytesOf<BigKey<4>>(file);
    case 512:
      return keyBytesOf<BigKey<8>>(file);
    default:
      FAIL("no key of " << keyWidth << " bits");
      return {};
  }
}

// The arrangements of some key sets' files together, each once, as the
// bytes of their keys.
inline std::set<std::string> arrangementsIn(const std::vector<std::string>& files,
                                            unsigned int keyWidth) {
  const std::size_t width = keyWidth / 8;
  std::set<std::string> all;
  for (const std::string& file : files) {
    const std::string keys = keyBytesOf(file, keyWidth);
    REQUIRE(keys.size() % width == 0);
    // (never an empty run)
    CHECK_FALSE(keys.empty());
    for (std::size_t at = 0; at < keys.size(); at += width) {
      all.insert(keys.substr(at, width));
    }
  }
  return all;
}

// The files of a saved search's folder that neither its state names nor,
// of a level a pause cut short, the sidecar beside it (kPartsFile, the
// parts of the passes done and the runs of the pass halted that it names),
// their names in a line: none (an empty line), after a stop's save,
// whatever the stop kept.
inline std::string unnamedFiles(const std::filesystem::path& folder) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  std::set<std::string> named = {"state.bin"};
  for (const sliding::detail::SavedSide& side : st.side) {
    named.insert(side.prev);
    named.insert(side.cur);
    for (const auto& [level, name] : side.stored) {
      named.insert(name);
    }
    for (const auto& [level, name] : side.wall) {
      named.insert(name);
    }
  }
  named.insert(st.visitedSets.begin(), st.visitedSets.end());
  named.insert(st.goalVisitedSets.begin(), st.goalVisitedSets.end());
  sliding::detail::SavedParts parts;
  if (sliding::detail::readSavedParts(folder, parts)) {
    named.insert(std::string(sliding::detail::kPartsFile));
    for (const auto& part : parts.parts) {
      named.insert(part.first);
    }
    if (parts.blocks) {
      for (const auto* runs : {&parts.blocks->runs, &parts.blocks->oneWay}) {
        for (const auto& run : *runs) {
          named.insert(run.first);
        }
      }
    }
  }
  std::set<std::string> unnamed;
  for (const auto& e : std::filesystem::directory_iterator(folder)) {
    const std::string name = e.path().filename().string();
    if (!named.contains(name)) {
      unnamed.insert(name);
    }
  }
  std::string line;
  for (const std::string& name : unnamed) {
    line += (line.empty() ? "" : " ") + name;
  }
  return line;
}

// A saved search by its arrangements: each end's depth, its levels by level
// (the newest two and those it keeps, wherever their files are), and its
// visited sets, set for set in the state's order; with the counts the state
// keeps.
struct SavedSets {
  std::array<unsigned int, 2> depth{};
  std::uint64_t visited = 0;
  std::uint64_t oneWayRepeats = 0;
  std::array<std::map<unsigned int, std::string>, 2> levels;
  std::array<std::vector<std::string>, 2> sets;
  bool operator==(const SavedSets&) const = default;
};

inline SavedSets savedSets(const std::filesystem::path& folder, unsigned int keyWidth) {
  using sliding::detail::SavedLevel;
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  SavedSets s;
  s.visited = st.visited;
  s.oneWayRepeats = st.oneWayRepeats;
  for (int i = 0; i < 2; i++) {
    const sliding::detail::SavedSide& side = st.side[i];
    const auto end = static_cast<std::size_t>(i);
    s.depth.at(end) = side.depth;
    if (!side.cur.empty()) {
      s.levels.at(end)[side.depth] =
          keyBytesOf(sliding::detail::levelPath(folder, st, i, SavedLevel::Cur), keyWidth);
    }
    if (!side.prev.empty()) {
      s.levels.at(end)[side.depth - 1] =
          keyBytesOf(sliding::detail::levelPath(folder, st, i, SavedLevel::Prev), keyWidth);
    }
    for (std::size_t k = 0; k < side.stored.size(); k++) {
      s.levels.at(end)[side.stored[k].first] =
          keyBytesOf(sliding::detail::storedPath(folder, st, i, k), keyWidth);
    }
    for (const std::string& name : i == 0 ? st.visitedSets : st.goalVisitedSets) {
      s.sets.at(end).push_back(keyBytesOf(folder / name, keyWidth));
    }
  }
  return s;
}

// The levels each end's visited sets hold. Every set holds whole levels of
// its end older than the newest two and nothing else, no level twice: a
// level is in whole or not at all (what restoreVisited goes by when it
// looks a level up by its first arrangement), and no merge cut short is
// ever taken for a set.
inline std::array<std::set<unsigned int>, 2> levelsInSets(const SavedSets& s, unsigned int keyWidth) {
  const std::size_t width = keyWidth / 8;
  std::array<std::set<unsigned int>, 2> in;
  for (std::size_t end = 0; end < 2; end++) {
    INFO((end == 0 ? "the start end" : "the goal end"));
    // each arrangement of the levels that may be in, and its level
    std::map<std::string, unsigned int> levelOf;
    std::map<unsigned int, std::size_t> sizes;
    for (const auto& [level, keys] : s.levels.at(end)) {
      if (level + 2 > s.depth.at(end)) {
        continue;
      }
      REQUIRE(keys.size() % width == 0);
      sizes[level] = keys.size() / width;
      for (std::size_t at = 0; at < keys.size(); at += width) {
        // (no two levels share an arrangement)
        REQUIRE(levelOf.emplace(keys.substr(at, width), level).second);
      }
    }
    std::map<unsigned int, std::size_t> held;
    std::set<std::string> seen;
    for (const std::string& set : s.sets.at(end)) {
      REQUIRE(set.size() % width == 0);
      // (never an empty set: a merge cut short leaves none behind)
      CHECK_FALSE(set.empty());
      for (std::size_t at = 0; at < set.size(); at += width) {
        const std::string key = set.substr(at, width);
        const auto it = levelOf.find(key);
        REQUIRE(it != levelOf.end());
        REQUIRE(seen.insert(key).second);
        held[it->second]++;
      }
    }
    for (const auto& [level, count] : held) {
      INFO("level " << level);
      CHECK(count == sizes.at(level));
      in.at(end).insert(level);
    }
  }
  return in;
}

// A board and a search of it, for the cases of a saved search taken up
// (most keep every level, with nested slides, so with visited sets):
// `make` gives the search in a work folder (and an offload folder beside
// it, for the search that has one). With `prepare`, what the search is
// made from is put in a fresh work folder first (a saved search it carries
// on as another, such as the relaxed puzzle's): stoppedAt and the keep-work
// harness call it; the cases of group P and C have none.
struct TakeUpKind {
  std::string name;
  const GridBoard* board;
  std::function<SlideSearch(const std::filesystem::path& work)> make;
  std::function<void(const std::filesystem::path& work)> prepare = {};
};

// The same search stopped `depth` moves deep in one run from its start.
inline SavedSets stoppedAt(const TakeUpKind& kind, unsigned int depth) {
  const ScratchDir scratch("slidetakeupone");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard& g = *kind.board;
  if (kind.prepare) {
    kind.prepare(dir);
  }
  SlideSearch s = kind.make(dir);
  s.maxDepth = depth;
  REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  REQUIRE(s.saved);
  REQUIRE(s.depth == depth);
  return savedSets(dir / searchName(g.puz, g.pr(), *g.start, s).folder, s.keyWidth);
}

// What a move of a search is, for choosing where to stop it inside its
// expansion: the end whose level it expands (0 the start's), that level's
// blocks, the grabs a pass takes of them (kBlocksPerGrab blocks each, the
// last perhaps fewer) and the passes the move is made in.
struct KeepWorkMove {
  int end = 0;
  std::size_t blocks = 0;
  std::size_t grabs = 0;
  unsigned int passes = 1;
};

// How a stop is run: the threads of the run stopped and of the runs that
// carry it on (0: the kind's), and whether the search is carried on to its
// end after the move (else only to that move's end). With `arm`, the search
// of the run stopped is changed by it first (a disk that fills as the pause
// writes what it keeps, say); `keeps` false where the pause is then to keep
// nothing of the pass it halted, and to be saved all the same. With
// `carryArm`, the search of the first run that carries the search on is
// changed by it first (a look at the folder as that run finds its way in).
struct KeepWorkRun {
  unsigned int stopThreads = 0;
  unsigned int carryThreads = 0;
  bool toEnd = true;
  std::function<void(SlideSearch&)> arm = {};
  bool keeps = true;
  std::function<void(SlideSearch&)> carryArm = {};
};

// What a stop came to.
struct KeepWorkResult {
  SlideGrabStop at;
  // stopAtGrab stopped the search (the pass had blocks past the grabs it
  // names), and the blocks it let the pass take (SlideSearch::grabStopped)
  bool stopped = false;
  std::uint64_t blocksTaken = 0;
  // what the pause handed its save of the pass it halted (group D:
  // SlideSearch::blocksKept), and the arrangements of the runs, each kind's,
  // read from their files while the save held them (onBlocksKept)
  std::optional<SlideBlocksKept> blocksKept;
  std::set<std::string> keptRuns;
  std::set<std::string> keptOneWay;
  // the run stopped: whether it cut the move short, and the passes of a
  // move made in parts it kept (group C)
  bool levelCut = false;
  unsigned int partsKept = 0;
  // the sidecar its save left beside the state (D.3: the passes done and
  // the blocks done, named), read back; none where the pause had nothing
  // to keep (no pass done and no arrangement expanded) or could keep none
  std::optional<sliding::detail::SavedParts> sidecar;
  // the visited sets after the move were compared set for set (the merge
  // into them beside the move had not begun at the stop, or was whole);
  // else as each end's arrangements, a merge stopped part way through its
  // cascade leaving other sets of the same arrangements
  bool setForSet = false;
  // the run that carried the search on: the blocks and passes of the move
  // it took up instead of making them again (SlideSearch::blocksTakenUp,
  // partsTakenUp). The blocks are 0 until group D keeps them (D.4: then
  // the blocks the stop kept, blocksTaken).
  std::uint64_t blocksTakenUp = 0;
  unsigned int partsTakenUp = 0;
};

// Group D's proof (SLIDE-PAUSE-KEEP-WORK-PLAN, D.1): a search of a kind
// stopped inside a move's expansion (SlideSearch::stopAtGrab, the same stop
// as a user's pause there), carried on, and compared with the same search
// never stopped. Made once for a kind: the search run to its end, what each
// move is (moves()), its path, count and levels; the search stopped
// between two moves at a depth is made when first asked for (between).
//
// stopAndCarryOn checks, for a stop inside the move from `move` moves deep:
// - the run stopped: saved, at the move before (the levels, the depth and
//   the count of the search stopped there between two moves), and the
//   grabs expanded of the pass stopped exactly those the stop names,
//   whatever the thread count;
// - what the pause kept of the pass it halted (group D, D.2): the blocks
//   before the stop, their arrangements those of the level's file; the
//   runs files in the search's folder while the save held them, holding
//   what those blocks reach and nothing else, and with the blocks left
//   expanded afresh what the whole pass reaches (the level search's own
//   check, SlideSearch::proveBlocksKept); the flush told to its end; and
//   (D.3) the runs left in the folder, named by the sidecar beside the
//   state with the arrangement the pass would go on from, the level
//   expanded and where the other end stood, nothing in the folder that
//   neither names, and no sidecar where nothing was expanded and no pass
//   done;
// - carried on to the move's end: every level, as arrangements, the
//   visited sets (set for set where the stop left them so, else as each
//   end's arrangements; each set whole levels), the count and the one-way
//   repeats of the search stopped there between two moves, and nothing
//   left of what the pause kept (no sidecar, no file the state does not
//   name);
// - carried on to the end (KeepWorkRun::toEnd, and always for the move
//   that ends the search): the path, the levels told by all the runs
//   together, the count and the one-way repeats (of a search from both
//   ends only: one from the start alone counts its last level as far as
//   its threads got), and the search's folder gone.
class KeepWorkHarness {
 public:
  explicit KeepWorkHarness(TakeUpKind kind) : kind_(std::move(kind)) { reference(); }

  [[nodiscard]] const TakeUpKind& kind() const { return kind_; }
  // Each move of the search never stopped, by the depth it starts from
  // (SlideGrabStop::move), from the first of the run to the one that ended
  // it (lastMove: the ends met, or the goal was reached).
  [[nodiscard]] const std::map<std::uint64_t, KeepWorkMove>& moves() const { return moves_; }
  [[nodiscard]] std::uint64_t lastMove() const { return moves_.rbegin()->first; }
  [[nodiscard]] bool fromGoal() const { return fromGoal_; }
  // The bits of the key the search ran in (SlideSearch::keyWidth).
  [[nodiscard]] unsigned int keyWidth() const { return keyWidth_; }

  // The search stopped `depth` moves deep between two moves, in one run.
  const SavedSets& between(std::uint64_t depth) {
    const auto it = between_.find(depth);
    if (it != between_.end()) {
      return it->second;
    }
    return between_.emplace(depth, stoppedAt(kind_, static_cast<unsigned int>(depth)))
        .first->second;
  }

  // Stops for a sweep of the moves from `from` to `to` (at most lastMove):
  // in each pass of each move (with `everyPass`; else in the first and the
  // last), after 0 grabs, 1, half the pass's and all but its last.
  [[nodiscard]] std::vector<SlideGrabStop> points(std::uint64_t from, std::uint64_t to,
                                                  bool everyPass) const {
    std::vector<SlideGrabStop> out;
    for (const auto& [depth, move] : moves_) {
      if (depth < from || depth > to) {
        continue;
      }
      std::set<unsigned int> passes = {0, move.passes - 1};
      for (unsigned int p = 0; everyPass && p < move.passes; p++) {
        passes.insert(p);
      }
      for (const unsigned int pass : passes) {
        for (const std::size_t grabs : std::set<std::size_t>{0, 1, move.grabs / 2, move.grabs - 1}) {
          if (grabs < move.grabs) {
            out.push_back(SlideGrabStop{
                .on = true, .move = depth, .end = move.end, .pass = pass, .grabs = grabs});
          }
        }
      }
    }
    return out;
  }

  // The search stopped at `at` (its `on` set here) and not carried on: the
  // checks of the run stopped and of what its pause kept, as the class's
  // comment says, at the cost of one run. For sweeps of many stops.
  KeepWorkResult stopOnly(const SlideGrabStop& at, const KeepWorkRun& run = {}) {
    INFO(kind_.name << ": stopped in the move from " << at.move << " moves deep, pass " << at.pass
                    << ", after " << at.grabs << " grabs");
    KeepWorkResult r;
    r.at = at;
    r.at.on = true;
    const ScratchDir scratch("slidekeepstop");
    const std::filesystem::path dir = scratch.path() / "work";
    if (kind_.prepare) {
      kind_.prepare(dir);
    }
    std::vector<std::string> told;
    (void)stopRun(run, dir, r, told);
    return r;
  }

  // The search stopped at `at` (its `on` set here) in the work folder `dir`,
  // a folder of the caller's own, and left there: the checks of the run
  // stopped and of what its pause kept, as stopOnly makes them. Gives the
  // search's folder (empty where the stop did not stop the search), for a
  // case that goes on with it (carryOnIn).
  std::filesystem::path stopIn(const std::filesystem::path& dir, const SlideGrabStop& at,
                               KeepWorkResult& r, const KeepWorkRun& run = {}) {
    INFO(kind_.name << ": stopped in the move from " << at.move << " moves deep, pass " << at.pass
                    << ", after " << at.grabs << " grabs");
    r = {};
    r.at = at;
    r.at.on = true;
    if (kind_.prepare) {
      kind_.prepare(dir);
    }
    std::vector<std::string> told;
    return stopRun(run, dir, r, told);
  }

  // The saved search in the work folder `dir`, the search of this kind
  // saved `r.at.move` moves deep in whatever way (a stop inside the move
  // from there, the folder as a run killed during that stop's save leaves
  // it, a sidecar spoilt), carried on and compared with the search never
  // stopped as stopAndCarryOn compares it, but for the levels the runs told
  // and the visited sets set for set (each end's arrangements are). What
  // the run that carried it on took up goes into `r`; its log is given.
  std::vector<std::string> carryOnIn(const std::filesystem::path& dir, KeepWorkResult& r,
                                     const KeepWorkRun& run = {}) {
    INFO(kind_.name << ": carried on from " << r.at.move << " moves deep");
    const GridBoard& g = *kind_.board;
    r.setForSet = false;
    std::vector<std::string> log;
    carryOn(run, dir, dir / searchName(g.puz, g.pr(), *g.start, kind_.make(dir)).folder, r,
            nullptr, &log);
    return log;
  }

  // The search stopped at `at` (its `on` set here), carried on and
  // compared, as the class's comment says. A stop that did not stop the
  // search (no such pass, or no blocks past its grabs; a search from the
  // start alone that reached the goal first) is told so (stopped false),
  // and nothing more is checked.
  KeepWorkResult stopAndCarryOn(const SlideGrabStop& at, const KeepWorkRun& run = {}) {
    INFO(kind_.name << ": stopped in the move from " << at.move << " moves deep, pass " << at.pass
                    << ", after " << at.grabs << " grabs");
    KeepWorkResult r;
    r.at = at;
    r.at.on = true;
    const ScratchDir scratch("slidekeepwork");
    const std::filesystem::path dir = scratch.path() / "work";
    if (kind_.prepare) {
      kind_.prepare(dir);
    }
    std::vector<std::string> told;
    const std::filesystem::path folder = stopRun(run, dir, r, told);
    if (!r.stopped) {
      return r;
    }
    std::vector<std::string> log;
    carryOn(run, dir, folder, r, &told, &log);
    // the run that carried it on found nothing wrong with the sidecar; and
    // (until a search goes on from the blocks kept, D.4: then
    // r.blocksTakenUp says they were used) read, checked and let go of them
    const auto says = [&log](const std::string& text) {
      return std::ranges::any_of(
          log, [&](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    CHECK_FALSE(says("is not taken up ("));
    CHECK(says("is not taken up yet: the pass is expanded again from its first block.") ==
          r.sidecar.has_value());
    return r;
  }

 private:
  // The saved search in `folder` of the work folder `dir`, saved r.at.move
  // moves deep, carried on to the move's end, then (run.toEnd, and always
  // for the move that ends the search) to the search's end, and compared as
  // the class's comment says. `told`: the levels the runs before told, the
  // levels these tell checked with them (none: not checked). `log`, when
  // set, gets the lines of the first run that carries it on.
  void carryOn(const KeepWorkRun& run, const std::filesystem::path& dir,
               const std::filesystem::path& folder, KeepWorkResult& r,
               std::vector<std::string>* told, std::vector<std::string>* log) {
    const GridBoard& g = *kind_.board;
    const SlideGrabStop at = r.at;
    // (the move's end, when the search goes on after it)
    const bool movesOn = at.move < lastMove();
    std::mutex logLock;
    bool first = true;
    const auto carry = [&](unsigned int maxDepth, LevelSizes& levels) {
      SlideSearch s = kind_.make(dir);
      if (run.carryThreads != 0) {
        s.threads = run.carryThreads;
      }
      s.maxDepth = maxDepth;
      levels.watch(s);
      const bool isFirst = std::exchange(first, false);
      if (log != nullptr && isFirst) {
        s.onLog = [&logLock, log](LogLevel, const std::string& line) {
          const std::lock_guard<std::mutex> held(logLock);
          log->push_back(line);
        };
      }
      if (run.carryArm && isFirst) {
        run.carryArm(s);
      }
      std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
      // (what they hear is gone with this call)
      s.onLog = nullptr;
      s.onGrab = nullptr;
      s.onPart = nullptr;
      CHECK(s.resumed);
      return std::make_pair(std::move(s), std::move(path));
    };
    if (movesOn) {
      INFO("carried on to the move's end");
      LevelSizes levels;
      const auto [second, path] = carry(static_cast<unsigned int>(at.move + 1), levels);
      r.blocksTakenUp = second.blocksTakenUp;
      r.partsTakenUp = second.partsTakenUp;
      CHECK_FALSE(path.has_value());
      REQUIRE(second.outcome == SlideOutcome::Stopped);
      REQUIRE(second.depth == at.move + 1);
      const SavedSets now = savedSets(folder, second.keyWidth);
      const SavedSets& after = between(at.move + 1);
      CHECK(now.depth == after.depth);
      CHECK(now.visited == after.visited);
      CHECK(now.oneWayRepeats == after.oneWayRepeats);
      for (std::size_t end = 0; end < 2; end++) {
        INFO((end == 0 ? "the start end" : "the goal end"));
        // (which levels differ, when any does)
        for (const auto& [level, keys] : after.levels.at(end)) {
          INFO("level " << level);
          const auto it = now.levels.at(end).find(level);
          REQUIRE(it != now.levels.at(end).end());
          CHECK((it->second == keys));
        }
        CHECK(now.levels.at(end).size() == after.levels.at(end).size());
        if (r.setForSet) {
          CHECK((now.sets.at(end) == after.sets.at(end)));
        } else {
          CHECK((arrangementsOf(now.sets.at(end), second.keyWidth) ==
                 arrangementsOf(after.sets.at(end), second.keyWidth)));
        }
      }
      CHECK(levelsInSets(now, second.keyWidth) == levelsInSets(after, second.keyWidth));
      // nothing is left of what the pause kept: the move is whole
      CHECK_FALSE(std::filesystem::exists(folder / std::string(sliding::detail::kPartsFile)));
      CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
      if (told != nullptr) {
        // (the levels told so far: those of the search never stopped)
        told->insert(told->end(), levels.lines.begin(), levels.lines.end());
        CHECK(told->size() == at.move + 1 - moves_.begin()->first);
        REQUIRE(told->size() <= levels_.size());
        CHECK(std::equal(told->begin(), told->end(), levels_.begin()));
      }
    }

    // and to its end
    if (run.toEnd || !movesOn) {
      INFO("carried on to the end");
      LevelSizes levels;
      const auto [last, path] = carry(0, levels);
      if (!movesOn) {
        r.blocksTakenUp = last.blocksTakenUp;
        r.partsTakenUp = last.partsTakenUp;
      }
      REQUIRE(path.has_value());
      CHECK(last.outcome == SlideOutcome::Found);
      CHECK(path->getMoves() == path_->getMoves());
      CHECK(placesAlong(*path) == placesAlong(*path_));
      if (told != nullptr) {
        told->insert(told->end(), levels.lines.begin(), levels.lines.end());
        CHECK(*told == levels_);
      }
      if (fromGoal_) {
        CHECK(last.visited == visited_);
        CHECK(last.oneWayRepeats == oneWayRepeats_);
      }
      CHECK_FALSE(std::filesystem::exists(folder));
      if (!kind_.prepare) {
        CHECK(std::filesystem::is_empty(dir));
      }
    }
  }

  // The run stopped at r.at in the work folder `dir` (stopAndCarryOn's and
  // stopOnly's): the checks of the run stopped and of what its pause kept,
  // its levels told into `told`, and what it came to into `r`. Gives the
  // search's folder; empty where the stop did not stop the search.
  std::filesystem::path stopRun(const KeepWorkRun& run, const std::filesystem::path& dir,
                                KeepWorkResult& r, std::vector<std::string>& told) {
    const GridBoard& g = *kind_.board;
    const SlideGrabStop at = r.at;
    const bool movesOn = at.move < lastMove();

    // the run stopped, its grabs of the pass counted as they are expanded
    SlideSearch first = kind_.make(dir);
    if (run.stopThreads != 0) {
      first.threads = run.stopThreads;
    }
    first.stopAtGrab = r.at;
    first.maxDepth = movesOn ? static_cast<unsigned int>(at.move + 1) : 0;
    SlideMoveTell tell;
    first.moveTell = &tell;
    std::atomic<std::uint64_t> moveAt{0};
    std::atomic<std::size_t> grabbed{0};
    std::atomic<std::size_t> furthest{0};
    std::atomic<std::size_t> blocksTold{0};
    first.onDepth = [&](std::uint64_t depth) { moveAt.store(depth); };
    first.onGrab = [&](std::size_t end, std::size_t blocks) {
      if (moveAt.load() == at.move && tell.snapshot().pass == at.pass + 1) {
        grabbed.fetch_add(1);
        blocksTold.store(blocks);
        std::size_t was = furthest.load();
        while (was < end && !furthest.compare_exchange_weak(was, end)) {
        }
      }
    };
    // what the pause keeps of the pass (group D): checked by the level
    // search as it halts, and its runs read here while the save holds them
    first.proveBlocksKept = true;
    SlideStopProgress stopping;
    first.stopProgress = &stopping;
    bool runsRead = false;
    bool flushedBySave = false;
    first.onBlocksKept = [&](const SlideBlocksKept& kept) {
      // (the flush is over before the save has anything in hand)
      flushedBySave = !stopping.flushing.load();
      for (const std::vector<std::string>* files : {&kept.runFiles, &kept.oneWayFiles}) {
        for (const std::string& file : *files) {
          CHECK(std::filesystem::path(file).parent_path().parent_path() == dir);
        }
      }
      r.keptRuns = arrangementsIn(kept.runFiles, first.keyWidth);
      r.keptOneWay = arrangementsIn(kept.oneWayFiles, first.keyWidth);
      runsRead = true;
    };
    if (run.arm) {
      run.arm(first);
    }
    LevelSizes firstLevels;
    firstLevels.watch(first);
    const std::optional<Separation> stoppedPath = findSlidePath(g.puz, g.pr(), *g.start, first);
    r.stopped = first.grabStopped.has_value();
    if (!r.stopped) {
      CHECK(first.stopAtGrab.on);
      CHECK_FALSE(first.blocksKept.has_value());
      return {};
    }
    r.blocksTaken = *first.grabStopped;
    r.levelCut = first.levelCut;
    r.partsKept = first.partsKept;
    r.blocksKept = first.blocksKept;
    CHECK_FALSE(stoppedPath.has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.stop.kind() == StopKind::Pause);
    CHECK_FALSE(first.stopAtGrab.on);
    CHECK(first.saved);
    CHECK(first.savedAsStopped);
    CHECK(first.depth == at.move);
    // exactly the grabs named, and the blocks before the stop, whatever
    // the threads
    const KeepWorkMove& move = moves_.at(at.move);
    CHECK(r.blocksTaken == at.grabs * sliding::detail::kBlocksPerGrab);
    CHECK(r.blocksTaken < move.blocks);
    CHECK(grabbed.load() == at.grabs);
    CHECK(furthest.load() == r.blocksTaken);
    told = firstLevels.lines;
    const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, first).folder;
    // saved as the search stopped between the moves: its levels and count
    // (the visited sets may hold the level that waited beside the move)
    // (in the first move of a search made afresh, against the start: no
    // depth limit stops a search there, 0 being none)
    const SavedSets paused = savedSets(folder, first.keyWidth);
    if (at.move == 0) {
      CHECK(paused.depth == std::array<unsigned int, 2>{});
      CHECK(paused.visited == 0);
      r.setForSet = movesOn;
    } else {
      const SavedSets& before = between(at.move);
      CHECK(paused.depth == before.depth);
      CHECK(paused.levels == before.levels);
      CHECK(paused.visited == before.visited);
      CHECK(paused.oneWayRepeats == before.oneWayRepeats);
      r.setForSet =
          movesOn && (paused.sets == before.sets || paused.sets == between(at.move + 1).sets);
    }

    // What the pause kept of the pass it halted: the blocks before the
    // stop, each expanded whole and once.
    INFO("what the pause kept of the pass");
    if (!run.keeps) {
      // (nothing, where it could not: the search saved as a stop that kept
      // nothing saves it)
      CHECK_FALSE(first.blocksKept.has_value());
      CHECK_FALSE(first.blocksProof.has_value());
      CHECK_FALSE(runsRead);
      CHECK_FALSE(stopping.flushing.load());
      CHECK_FALSE(std::filesystem::exists(folder / std::string(sliding::detail::kPartsFile)));
      CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
      return folder;
    }
    REQUIRE(first.blocksKept.has_value());
    const SlideBlocksKept& kept = *first.blocksKept;
    CHECK(kept.end == move.end);
    CHECK(kept.depth == paused.depth.at(static_cast<std::size_t>(kept.end)));
    CHECK(kept.pass == at.pass);
    CHECK(kept.passes == move.passes);
    CHECK(kept.blocks == r.blocksTaken);
    // (of the level's blocks as this run cut them: a level made in memory
    // is cut where the threads of its merge met, so by their number, and
    // not as the search never stopped cut it, KeepWorkMove::blocks)
    CHECK(kept.blocks < kept.ofBlocks);
    if (at.grabs != 0) {
      CHECK(kept.ofBlocks == blocksTold.load());
    }
    // (their arrangements: those of the level as it is saved that come
    // before the first one not expanded, however the save cut its blocks;
    // a block holds kBlockKeys at the most, and the stop leaves some)
    {
      const std::size_t width = first.keyWidth / 8;
      const std::string& level =
          paused.levels.at(static_cast<std::size_t>(kept.end)).at(kept.depth);
      REQUIRE(kept.next.size() * sizeof(std::uint64_t) == width);
      const std::string next(reinterpret_cast<const char*>(kept.next.data()), width);
      std::size_t before = 0;
      while (before * width < level.size() && level.compare(before * width, width, next) != 0) {
        before++;
      }
      CHECK(before * width < level.size());
      CHECK(kept.keys == before);
      CHECK(kept.keys <= kept.blocks * levels::kBlockKeys);
      CHECK((kept.keys == 0) == (kept.blocks == 0));
    }
    // the runs: files of the search's folder, read whole while the save
    // held them, with as many arrangements as it says, no fewer than each
    // kind's own (one reached from several threads is in several runs)
    CHECK(runsRead);
    CHECK(flushedBySave);
    CHECK(kept.runFiles.size() == kept.runs);
    CHECK(kept.oneWayFiles.size() == kept.oneWayRuns);
    CHECK(r.keptRuns.size() <= kept.runKeys);
    CHECK(r.keptOneWay.size() <= kept.oneWayKeys);
    CHECK((kept.runKeys == 0) == r.keptRuns.empty());
    CHECK((kept.oneWayKeys == 0) == r.keptOneWay.empty());
    if (kept.blocks == 0) {
      CHECK(kept.runs + kept.oneWayRuns == 0);
    }
    if (kept.runs + kept.oneWayRuns != 0) {
      CHECK(kept.fileBytes > 0);
    }
    // the flush was told to its end, in bytes of keys: all the threads
    // held, written
    CHECK_FALSE(stopping.flushing.load());
    CHECK(stopping.flushTotalBytes.load() == kept.flushBytes);
    CHECK(stopping.flushDoneBytes.load() == kept.flushBytes);
    CHECK(kept.flushBytes % (first.keyWidth / 8) == 0);
    // the level search's own check (SlideSearch::proveBlocksKept): the
    // runs hold exactly what the blocks before the watermark reach, none of
    // them reaches the goal, and with the blocks left expanded afresh they
    // come to the whole pass (but where a block left reaches the goal, in
    // the last move of a search from the start alone)
    REQUIRE(first.blocksProof.has_value());
    CHECK(first.blocksProof->checked);
    CHECK_THAT(first.blocksProof->wrong, Catch::Matchers::IsEmpty());
    CHECK((first.blocksProof->wholeChecked || (!fromGoal_ && !movesOn)));
    // What the save left of it (D.3): the runs in the folder, named by the
    // sidecar beside the state, which says what the pause handed over; no
    // sidecar where there was nothing to keep (no pass done, no arrangement
    // expanded), and nothing in the folder that neither names.
    INFO("what the save left of it");
    const bool something = kept.keys != 0 || first.partsKept != 0;
    CHECK(kept.saved == something);
    sliding::detail::SavedParts side;
    const bool read = sliding::detail::readSavedParts(folder, side);
    CHECK(read == something);
    CHECK(std::filesystem::exists(folder / std::string(sliding::detail::kPartsFile)) == something);
    if (read) {
      const auto end = static_cast<std::size_t>(kept.end);
      sliding::detail::SavedSearch st;
      REQUIRE(sliding::detail::readState(folder, st, true));
      CHECK(side.keyWords * 64 == first.keyWidth);
      CHECK(side.end == end);
      CHECK(side.depth == kept.depth);
      CHECK(side.otherDepth == std::optional<unsigned int>(paused.depth.at(1 - end)));
      CHECK(side.passes == kept.passes);
      CHECK(side.nextPass == kept.pass);
      CHECK(side.nextPass == first.partsKept);
      CHECK(side.cuts.size() == std::size_t{side.passes - 1} * side.keyWords);
      CHECK(side.passSizes.size() == side.nextPass);
      // the level expanded: the state's newest of that end, as it is
      CHECK(side.cur == st.side[end].cur);
      CHECK(side.curBytes == std::filesystem::file_size(folder / side.cur));
      CHECK(side.curKeys * (first.keyWidth / 8) == paused.levels.at(end).at(kept.depth).size());
      // (the first pass counts the level, as far as it went)
      CHECK(side.counted == (kept.pass == 0 ? kept.keys : side.curKeys));
      REQUIRE(side.blocks.has_value());
      const sliding::detail::SavedBlocks& blocks = *side.blocks;
      CHECK(blocks.done == kept.blocks);
      CHECK(blocks.of == kept.ofBlocks);
      CHECK(blocks.keys == kept.keys);
      CHECK(blocks.next == kept.next);
      CHECK(blocks.flushBytes == kept.flushBytes);
      // the runs: the files the pause handed over, each kind's in its
      // order, whole, of as many arrangements as the sidecar says, and
      // still what they held while the save had them
      std::set<std::string> stateNames;
      for (const sliding::detail::SavedSide& saved : st.side) {
        stateNames.insert({saved.prev, saved.cur});
      }
      for (const bool one : {false, true}) {
        const auto& runs = one ? blocks.oneWay : blocks.runs;
        const std::vector<std::string>& files = one ? kept.oneWayFiles : kept.runFiles;
        REQUIRE(runs.size() == files.size());
        std::uint64_t keys = 0;
        for (std::size_t k = 0; k < runs.size(); k++) {
          INFO(files[k]);
          CHECK(folder / runs[k].first == std::filesystem::path(files[k]));
          CHECK_FALSE(stateNames.contains(runs[k].first));
          REQUIRE(std::filesystem::exists(files[k]));
          CHECK(keyBytesOf(files[k], first.keyWidth).size() ==
                runs[k].second * (first.keyWidth / 8));
          keys += runs[k].second;
        }
        CHECK(keys == (one ? kept.oneWayKeys : kept.runKeys));
        CHECK((arrangementsIn(files, first.keyWidth) == (one ? r.keptOneWay : r.keptRuns)));
      }
      r.sidecar = std::move(side);
    } else {
      for (const std::vector<std::string>* files : {&kept.runFiles, &kept.oneWayFiles}) {
        for (const std::string& file : *files) {
          INFO(file);
          CHECK_FALSE(std::filesystem::exists(file));
        }
      }
    }
    CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
    return folder;
  }

  // Each end's arrangements in a list of its sets.
  static std::set<std::string> arrangementsOf(const std::vector<std::string>& sets,
                                              unsigned int keyWidth) {
    const std::size_t width = keyWidth / 8;
    std::set<std::string> all;
    for (const std::string& set : sets) {
      REQUIRE(set.size() % width == 0);
      for (std::size_t at = 0; at < set.size(); at += width) {
        all.insert(set.substr(at, width));
      }
    }
    return all;
  }

  // The search never stopped: its path, count, levels and moves.
  void reference() {
    INFO(kind_.name << ", never stopped");
    const GridBoard& g = *kind_.board;
    const ScratchDir scratch("slidekeepworkref");
    const std::filesystem::path dir = scratch.path() / "work";
    if (kind_.prepare) {
      kind_.prepare(dir);
    }
    SlideSearch s = kind_.make(dir);
    LevelSizes levels;
    levels.watch(s);
    SlideMoveTell tell;
    s.moveTell = &tell;
    std::mutex lock;
    std::atomic<std::uint64_t> moveAt{0};
    s.onDepth = [&](std::uint64_t depth) { moveAt.store(depth); };
    s.onGrab = [&](std::size_t, std::size_t blocks) {
      const SlideMoveTell::State now = tell.snapshot();
      const std::lock_guard<std::mutex> held(lock);
      const auto [it, made] = moves_.try_emplace(moveAt.load());
      if (made) {
        it->second.end = static_cast<int>(now.side);
        it->second.blocks = blocks;
        it->second.grabs =
            (blocks + sliding::detail::kBlocksPerGrab - 1) / sliding::detail::kBlocksPerGrab;
        it->second.passes = std::max(now.passes, 1U);
      }
    };
    // (a half of the path, searched once the ends met with a window of
    // levels, is no move of the search)
    s.onHalf = [](SlideSearch& half, bool) {
      half.onGrab = nullptr;
      half.onDepth = nullptr;
    };
    path_ = findSlidePath(g.puz, g.pr(), *g.start, s);
    REQUIRE(path_.has_value());
    REQUIRE(s.outcome == SlideOutcome::Found);
    REQUIRE_FALSE(moves_.empty());
    levels_ = levels.lines;
    fromGoal_ = levels.fromGoal();
    visited_ = s.visited;
    oneWayRepeats_ = s.oneWayRepeats;
    keyWidth_ = s.keyWidth;
  }

  TakeUpKind kind_;
  std::map<std::uint64_t, KeepWorkMove> moves_;
  std::optional<Separation> path_;
  std::vector<std::string> levels_;
  bool fromGoal_ = false;
  std::uint64_t visited_ = 0;
  std::uint64_t oneWayRepeats_ = 0;
  unsigned int keyWidth_ = 0;
  std::map<std::uint64_t, SavedSets> between_;
};

}  // namespace sl::test
