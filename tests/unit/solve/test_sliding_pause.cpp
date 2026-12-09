// SPDX-License-Identifier: GPL-3.0-or-later
// What a pause of the slide search keeps and loses, by the phase of the
// move under way (docs/PLAN_REVIEW/SLIDE-RESUME-PAUSE-PLAN.md, step 1.1):
// the facts the Solver's Pause question is to state; and, from step 1.5, a
// pause as a move's last block is taken, which keeps the move. Each case
// lands a pause in one phase with the search's own callbacks (onDepth,
// onPart, onVisitedMerge, onGrab, the phase tell SlideSearch::phase), never
// by waiting a while, and checks the depth the search is saved at, the files
// its folder holds, the count it keeps, and that carried on it ends with the
// levels, the count and the path of a search never paused.
#include "shapelogic/base/stop.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>

#include "../scratch_dir.h"
#include "sliding_test_helpers.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::sliding;
using namespace sl::test;

namespace {

// The board: heartBoard(1) with its goal made one arrangement, searched
// with every position a stop (no grid) and nested slides, from both ends.
// 14 moves, 13 levels; from the eighth move on, the level each move expands
// has 4,000 to 20,000 arrangements (dozens of blocks: a pause asked as a
// move begins is heard before its expansion is done), and with nested
// slides every move has a level to merge into the visited sets beside it.
const GridBoard& pauseBoard() {
  static const GridBoard g = settledHeartBoard(1);
  return g;
}

// The search of the cases: two threads, its levels made in `parts` passes,
// every set a file as it is made, as deep in a long search.
SlideSearch pauseSearch(const std::filesystem::path& dir, unsigned int parts) {
  SlideSearch s = nestedSearch(0);
  s.threads = 2;
  s.parts = parts;
  s.workDir = dir.string();
  s.memoryLevelBytes = 1;
  return s;
}

// Every file under a folder with its bytes: a saved search as it stands.
std::map<std::string, std::string> folderFiles(const std::filesystem::path& dir) {
  std::map<std::string, std::string> files;
  if (!std::filesystem::exists(dir)) {
    return files;
  }
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    if (e.is_regular_file()) {
      std::ifstream in(e.path(), std::ios::binary);
      std::ostringstream bytes;
      bytes << in.rdbuf();
      files[std::filesystem::relative(e.path(), dir).string()] = bytes.str();
    }
  }
  return files;
}

// A saved search as its state.bin names it: each end's depth, the bytes of
// each of its levels (by end and level: the newest two and those stored),
// the bytes of each end's visited sets, and the files of its folder that the
// state does not name (none: nothing of a move cut short is left).
struct SavedView {
  std::array<unsigned int, 2> depth{};
  std::map<std::pair<int, unsigned int>, std::string> levels;
  std::array<std::vector<std::string>, 2> visited;
  std::set<std::string> unnamed;
};

SavedView savedView(const std::filesystem::path& dir) {
  SavedView v;
  std::vector<std::filesystem::path> folders;
  for (const auto& e : std::filesystem::directory_iterator(dir)) {
    if (e.is_directory()) {
      folders.push_back(e.path());
    }
  }
  REQUIRE(folders.size() == 1);
  const std::filesystem::path& place = folders.front();
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(place, st, true));
  const std::map<std::string, std::string> files = folderFiles(place);
  std::set<std::string> named = {"state.bin"};
  const auto bytesOf = [&](const std::string& name) {
    named.insert(name);
    const auto it = files.find(name);
    return it == files.end() ? std::string("(missing)") : it->second;
  };
  for (int end = 0; end < 2; end++) {
    const sliding::detail::SavedSide& side = st.side[end];
    v.depth[static_cast<std::size_t>(end)] = side.depth;
    const auto level = [&](unsigned int at, const std::string& name) {
      if (!name.empty()) {
        v.levels[{end, at}] = bytesOf(name);
      }
    };
    level(side.depth, side.cur);
    if (side.depth > 0) {
      level(side.depth - 1, side.prev);
    }
    for (const auto& [at, name] : side.stored) {
      level(at, name);
    }
    for (const std::string& name : end == 0 ? st.visitedSets : st.goalVisitedSets) {
      v.visited[static_cast<std::size_t>(end)].push_back(bytesOf(name));
    }
  }
  for (const auto& [name, bytes] : files) {
    if (!named.contains(name)) {
      v.unnamed.insert(name);
    }
  }
  return v;
}

// A search stopped between two moves, `depth` moves deep (a pause asked as
// the move before ended, onDepth): what a pause that keeps its move leaves.
struct Between {
  std::uint64_t visited = 0;
  std::vector<std::string> levels;
  SavedView saved;
};

// A search of the board never paused, and the same search paused between
// two moves at the depths asked for, made once per process (the cases share
// them).
class Reference {
 public:
  Reference() {
    const ScratchDir scratch("slidepauseref");
    const std::filesystem::path dir = scratch.path() / "work";
    SlideSearch s = pauseSearch(dir, 1);
    LevelSizes levels;
    levels.watch(s);
    // the depths whose next move merges a level into the visited sets
    // beside its expansion (onVisitedMerge is told only where two sets are
    // merged)
    std::uint64_t at = 0;
    bool searching = false;
    s.onDepth = [&](std::uint64_t depth) {
      at = depth;
      searching = true;
    };
    s.onVisitedMerge = [&](std::uint64_t) {
      if (searching) {
        mergedAt_.insert(at);
      }
    };
    path_ = findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, s);
    REQUIRE(path_.has_value());
    REQUIRE(s.outcome == SlideOutcome::Found);
    REQUIRE(path_->getMoves() == 14);
    levels_ = levels.lines;
    REQUIRE(levels_.size() == 13);
    visited_ = s.visited;
    // what each depth's move expands: the newest level of the end with the
    // fewer arrangements (the start end's on a tie), each end's first the
    // one arrangement it starts from
    std::uint64_t fromStart = 1;
    std::uint64_t fromGoal = 1;
    for (const std::string& line : levels_) {
      expands_.push_back(fromGoal < fromStart ? fromGoal : fromStart);
      const std::size_t colon = line.find(": ");
      const std::uint64_t size = std::stoull(line.substr(colon + 2));
      (line.starts_with("goal") ? fromGoal : fromStart) = size;
    }
  }

  [[nodiscard]] const Separation& path() const { return *path_; }
  [[nodiscard]] const std::vector<std::string>& levels() const { return levels_; }
  [[nodiscard]] std::uint64_t visited() const { return visited_; }
  [[nodiscard]] const std::set<std::uint64_t>& mergedAt() const { return mergedAt_; }
  // The arrangements the move at `depth` expands.
  [[nodiscard]] std::uint64_t expands(std::uint64_t depth) const {
    return expands_.at(static_cast<std::size_t>(depth));
  }

  // The search stopped between two moves, `depth` deep, its levels made in
  // `parts` passes.
  const Between& between(std::uint64_t depth, unsigned int parts) {
    const auto key = std::make_pair(depth, parts);
    if (const auto it = between_.find(key); it != between_.end()) {
      return it->second;
    }
    const ScratchDir scratch("slidepausebetween");
    const std::filesystem::path dir = scratch.path() / "work";
    const StopSource stop;
    SlideSearch s = pauseSearch(dir, parts);
    s.stop = stop.token();
    s.onDepth = [&](std::uint64_t at) {
      if (at >= depth) {
        stop.request(StopKind::Pause);
      }
    };
    LevelSizes levels;
    levels.watch(s);
    CHECK_FALSE(
        findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, s).has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(s.saved);
    REQUIRE(s.depth == depth);
    Between b;
    b.visited = s.visited;
    b.levels = levels.lines;
    b.saved = savedView(dir);
    return between_.emplace(key, std::move(b)).first->second;
  }

 private:
  std::optional<Separation> path_;
  std::vector<std::string> levels_;
  std::uint64_t visited_ = 0;
  std::set<std::uint64_t> mergedAt_;
  std::vector<std::uint64_t> expands_;
  std::map<std::pair<std::uint64_t, unsigned int>, Between> between_;
};

Reference& reference() {
  static Reference ref;
  return ref;
}

// What a pause leaves of the merge into the visited sets that runs beside a
// move's expansion (beside its first part's, in a move made in parts): the
// level that left the newest two going into an end's sets.
enum class VisitedLeft : std::uint8_t {
  // The move kept: the sets as a search stopped after it has them.
  AsStopped,
  // That merge stopped at its first arrangement: the level is in the list
  // all the same, a set of its own at its end (insertVisited), and the
  // sets are otherwise those of the search stopped before the move.
  Appended,
  // That merge done whole before the pause was heard (a move made in parts
  // cut short in a later part): the sets are those of the search stopped
  // after the move, though the move is cut.
  Whole,
};

// A search paused in a phase of a move: what it is saved as, against the
// same search stopped between two moves at `kept` (the depth before the
// move when the move is lost, after it when it is kept).
void checkPaused(const SlideSearch& paused, const std::vector<std::string>& told,
                 std::uint64_t progress, const std::filesystem::path& dir, std::uint64_t kept,
                 unsigned int parts, VisitedLeft visited) {
  Reference& ref = reference();
  const Between& b = ref.between(kept, parts);
  REQUIRE(paused.outcome == SlideOutcome::Stopped);
  CHECK(paused.saved);
  CHECK(paused.depth == kept);
  // the count is the one kept by a search stopped there: a move cut short
  // took its arrangements back off (and off the solve's progress)
  CHECK(paused.visited == b.visited);
  CHECK(progress == b.visited);
  // the levels told are those of the moves kept
  CHECK(told == b.levels);
  // the folder holds the levels of the search stopped there, byte for
  // byte, and nothing the state does not name: nothing of a move cut short
  // (its runs, its parts) is left
  const SavedView saved = savedView(dir);
  CHECK(saved.depth == b.saved.depth);
  CHECK(saved.levels == b.saved.levels);
  CHECK(saved.unnamed.empty());
  switch (visited) {
    case VisitedLeft::AsStopped: CHECK(saved.visited == b.saved.visited); break;
    case VisitedLeft::Appended: {
      std::size_t added = 0;
      for (std::size_t end = 0; end < 2; end++) {
        const std::vector<std::string>& now = saved.visited.at(end);
        const std::vector<std::string>& was = b.saved.visited.at(end);
        REQUIRE(now.size() >= was.size());
        CHECK(std::equal(was.begin(), was.end(), now.begin()));
        for (std::size_t k = was.size(); k < now.size(); k++) {
          added++;
          // (the set is one of the end's levels, its own file)
          CHECK(std::ranges::any_of(saved.levels, [&](const auto& level) {
            return level.first.first == static_cast<int>(end) && level.second == now[k];
          }));
        }
      }
      CHECK(added == 1);
      break;
    }
    case VisitedLeft::Whole:
      CHECK(saved.visited != b.saved.visited);
      CHECK(saved.visited == ref.between(kept + 1, parts).saved.visited);
      break;
  }
}

// The paused search carried on: it ends with the levels, the count and the
// path of a search never paused, and its folder goes with it.
void checkCarriedOn(const std::filesystem::path& dir, const std::vector<std::string>& told,
                    std::uint64_t progress) {
  Reference& ref = reference();
  std::atomic<std::uint64_t> counted{progress};
  SlideSearch on = pauseSearch(dir, 1);
  on.threads = 3;
  on.progress = &counted;
  LevelSizes levels;
  levels.watch(on);
  const std::optional<Separation> path =
      findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, on);
  REQUIRE(path.has_value());
  CHECK(on.resumed);
  CHECK(on.outcome == SlideOutcome::Found);
  CHECK(path->getMoves() == ref.path().getMoves());
  CHECK(placesAlong(*path) == placesAlong(ref.path()));
  CHECK(on.visited == ref.visited());
  // carried on, it adds only what it visits now
  CHECK(counted.load() == ref.visited());
  std::vector<std::string> all = told;
  all.insert(all.end(), levels.lines.begin(), levels.lines.end());
  CHECK(all == ref.levels());
  CHECK(std::filesystem::is_empty(dir));
}

// The deepest depth whose move merges a level into the visited sets beside
// its expansion, with a level of thousands of arrangements to expand, and
// the move not the last (whose end is the ends' meeting).
std::uint64_t mergingDepth() {
  Reference& ref = reference();
  std::optional<std::uint64_t> depth;
  for (const std::uint64_t d : ref.mergedAt()) {
    if (d + 2 < ref.levels().size() && ref.expands(d) > 4000) {
      depth = d;
    }
  }
  REQUIRE(depth.has_value());
  return *depth;
}

// Spins until `done` holds, which the search is about to make true; fails
// (instead of hanging) if it never does.
template <class F>
bool spinUntil(F done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline) {
      return false;
    }
    std::this_thread::yield();
  }
  return true;
}

// The grab of a move's expansion at whose end a pause is asked
// (SlideSearch::onGrab).
enum class Grab : std::uint8_t {
  // The first to end: the other threads are held at the ends of theirs
  // until the pause is asked, so none takes another grab first and the
  // blocks after theirs are left to take.
  First,
  // The one that takes the last block: none is left to take.
  Last,
};

// A run of the search of the cases, its levels made in `parts` passes,
// paused once at the end of a grab of the move from `depth` moves deep, in
// its pass `pass` (0 for a move made at once). The pause is asked only once
// the merge into the visited sets beside the move's first pass is whole
// (the phase tell's visitedDone come to its visitedTotal, which the merge
// adds at the end of its last step, past its last look at the stop): a
// merge still under way would hear the pause itself and cut the move, at
// whichever grab it came (the visited wait).
struct GrabPause {
  SlideSearch search;
  LevelSizes levels;
  std::atomic<std::uint64_t> progress{0};
  // the pause was asked, in a move of so many passes (1: made at once), and
  // no wait in the callback ran out of time
  bool asked = false;
  unsigned int passes = 0;
  bool waited = true;
};

void pauseAtGrab(const std::filesystem::path& dir, std::uint64_t depth, unsigned int parts,
                 unsigned int pass, Grab grab, GrabPause& run) {
  std::filesystem::remove_all(dir);
  const StopSource stop;
  SlidePhaseProgress phase;
  run.search = pauseSearch(dir, parts);
  run.search.stop = stop.token();
  run.search.progress = &run.progress;
  run.search.phase = &phase;
  // told on the search's thread, read on the threads that expand
  std::atomic<std::uint64_t> moveAt{0};
  std::atomic<unsigned int> passAt{0};
  std::atomic<unsigned int> of{1};
  std::atomic<bool> claimed{false};
  std::atomic<bool> asked{false};
  std::atomic<unsigned int> passes{0};
  std::atomic<bool> waited{true};
  run.search.onDepth = [&](std::uint64_t d) {
    passAt.store(0);
    of.store(1);
    moveAt.store(d);
  };
  run.search.onPart = [&](unsigned int p, unsigned int n) {
    passAt.store(p);
    of.store(n);
  };
  run.search.onGrab = [&](std::size_t end, std::size_t blocks) {
    if (moveAt.load() != depth || passAt.load() != pass || asked.load()) {
      return;
    }
    if (grab == Grab::Last ? end == blocks : !claimed.exchange(true)) {
      // (the merge runs on a thread that expands only once it is done, and
      // waits for nothing)
      if (!spinUntil([&] { return phase.visitedDone.load() >= phase.visitedTotal.load(); })) {
        waited.store(false);
      }
      passes.store(of.load());
      stop.request(StopKind::Pause);
      asked.store(true);
    } else if (grab == Grab::First && !spinUntil([&] { return asked.load(); })) {
      waited.store(false);
    }
  };
  run.levels.watch(run.search);
  CHECK_FALSE(
      findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, run.search)
          .has_value());
  run.asked = asked.load();
  run.passes = passes.load();
  run.waited = waited.load();
  run.search.stop = StopToken();
  run.search.phase = nullptr;
  run.search.onDepth = nullptr;
  run.search.onPart = nullptr;
  run.search.onGrab = nullptr;
}

}  // namespace

// The expansion. A pause heard while the move is expanded cuts it short:
// the search is saved at the move before, its arrangements taken back off
// the count, nothing of it left in the folder, and the move is expanded
// again from its start at Continue.
//
// Three landings: in a move made at once, at the first arrangement of the
// merge into the visited sets that runs beside the expansion (the phase
// the engine tells then is none, the move expanding); in a move made at
// once, at the end of the first grab of its blocks (onGrab), that merge
// whole by then; in a move made in parts, as its first part begins
// (onPart), before any block of it is expanded.
TEST_CASE("sliding pause: a pause in the expansion cuts the move short",
          "[solve][sliding][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepauseexpand");
  const std::filesystem::path dir = scratch.path() / "work";

  SECTION("a move made at once, beside its merge into the visited sets") {
    const std::uint64_t depth = mergingDepth();
    INFO("paused in the expansion of the move from " << depth << " moves deep");
    const StopSource stop;
    std::atomic<std::uint64_t> progress{0};
    SlidePhaseProgress phase;
    SlideSearch first = pauseSearch(dir, 1);
    first.stop = stop.token();
    first.progress = &progress;
    first.phase = &phase;
    std::uint64_t at = 0;
    bool searching = false;
    bool asked = false;
    SlidePhase seen = SlidePhase::None;
    first.onDepth = [&](std::uint64_t d) {
      at = d;
      searching = true;
    };
    first.onVisitedMerge = [&](std::uint64_t) {
      if (searching && at == depth && !asked) {
        asked = true;
        seen = phase.phase.load();
        stop.request(StopKind::Pause);
      }
    };
    LevelSizes levels;
    levels.watch(first);
    CHECK_FALSE(
        findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first).has_value());
    REQUIRE(asked);
    // (the expansion still under way, or done and waiting for the merge:
    // the same either way)
    CHECK((seen == SlidePhase::None || seen == SlidePhase::Visited));
    checkPaused(first, levels.lines, progress.load(), dir, depth, 1, VisitedLeft::Appended);
    checkCarriedOn(dir, levels.lines, progress.load());
  }

  SECTION("a move made at once, at its first grab, its merge into the visited sets whole") {
    const std::uint64_t depth = mergingDepth();
    INFO("paused at the first grab of the move from " << depth << " moves deep");
    GrabPause run;
    pauseAtGrab(dir, depth, 1, 0, Grab::First, run);
    REQUIRE(run.asked);
    CHECK(run.waited);
    CHECK(run.passes == 1);
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, depth, 1,
                VisitedLeft::Whole);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }

  SECTION("a move made in parts, as its first part begins") {
    for (const std::uint64_t depth : {9U, 11U}) {
      INFO("paused as the first part of the move from " << depth << " moves deep began");
      REQUIRE(ref.expands(depth) > 4000);
      const StopSource stop;
      std::atomic<std::uint64_t> progress{0};
      SlideSearch first = pauseSearch(dir, 3);
      first.stop = stop.token();
      first.progress = &progress;
      std::uint64_t at = 0;
      unsigned int passes = 0;
      first.onDepth = [&](std::uint64_t d) { at = d; };
      first.onPart = [&](unsigned int part, unsigned int of) {
        if (at == depth && part == 0) {
          passes = of;
          stop.request(StopKind::Pause);
        }
      };
      LevelSizes levels;
      levels.watch(first);
      CHECK_FALSE(findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first)
                      .has_value());
      REQUIRE(passes == 3);
      checkPaused(first, levels.lines, progress.load(), dir, depth, 3, VisitedLeft::Appended);
      checkCarriedOn(dir, levels.lines, progress.load());
    }
  }
}

// The visited wait: the move expanded whole, waiting for the level that left
// the newest two to go into the visited sets (the phase the engine tells is
// Visited). A pause there ends that merge, and the whole expansion is lost:
// the search is saved at the move before, as a pause in the expansion
// leaves it. The pause is landed by holding the merge at its first
// arrangement until the expanding threads have finished and told Visited.
TEST_CASE("sliding pause: a pause in the visited wait loses the whole expansion",
          "[solve][sliding][pause][parallel][slow]") {
  const ScratchDir scratch("slidepausevisited");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  INFO("paused in the visited wait of the move from " << depth << " moves deep");
  // A pool with a thread for the merge besides the two that expand, so
  // that the expansion ends while the merge is held. (Only so is Visited
  // told at all: with as many threads as its pool has, as the solve session
  // runs it, the search counts an expanding thread that never ran, and the
  // wait is told as the expansion, no phase.)
  ThreadPool pool(3);
  const StopSource stop;
  std::atomic<std::uint64_t> progress{0};
  SlidePhaseProgress phase;
  SlideSearch first = pauseSearch(dir, 1);
  first.pool = &pool;
  first.stop = stop.token();
  first.progress = &progress;
  first.phase = &phase;
  std::uint64_t at = 0;
  bool searching = false;
  bool waited = false;
  bool asked = false;
  std::uint64_t expanded = 0;
  std::uint64_t before = 0;
  first.onDepth = [&](std::uint64_t d) {
    at = d;
    searching = true;
    before = progress.load();
  };
  first.onVisitedMerge = [&](std::uint64_t) {
    if (searching && at == depth && !asked) {
      asked = true;
      waited = spinUntil([&] { return phase.phase.load() == SlidePhase::Visited; });
      // every arrangement of the level was expanded and counted
      expanded = progress.load() - before;
      stop.request(StopKind::Pause);
    }
  };
  LevelSizes levels;
  levels.watch(first);
  CHECK_FALSE(
      findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first).has_value());
  REQUIRE(asked);
  REQUIRE(waited);
  CHECK(expanded == reference().expands(depth));
  checkPaused(first, levels.lines, progress.load(), dir, depth, 1, VisitedLeft::Appended);
  checkCarriedOn(dir, levels.lines, progress.load());
}

namespace {

// A run of the search paused in a merge, which has no callback: a thread
// of the case's own watches the phase tell (SlideSearch::phase) and onDepth
// and onPart, and asks for the pause once the merge of the move (part < 0,
// the move made at once) or of the part `part` (of a move made in three)
// has begun, `from` moves deep or deeper, having seen that move's or that
// part's expansion first (so the merge is not the one before it). Its depth
// when the pause was asked inside that merge, still under way after the
// request; none when the run gave no such landing (the merge was done
// first, or the ends met), which the case tries again.
struct MergePause {
  SlideSearch search;
  LevelSizes levels;
  std::atomic<std::uint64_t> progress{0};
  std::optional<std::uint64_t> depth;
};

void pauseInMerge(const std::filesystem::path& dir, int part, std::uint64_t from, MergePause& run) {
  const Reference& ref = reference();
  std::filesystem::remove_all(dir);
  const StopSource stop;
  SlidePhaseProgress phase;
  run.search = pauseSearch(dir, part < 0 ? 1 : 3);
  run.search.stop = stop.token();
  run.search.progress = &run.progress;
  run.search.phase = &phase;
  // the depth, the part under way and how many the move has, and every part
  // begun (so the watcher can tell that none began since it looked)
  std::atomic<std::uint64_t> at{0};
  std::atomic<unsigned int> inPart{0};
  std::atomic<unsigned int> of{0};
  std::atomic<std::uint64_t> begun{0};
  run.search.onDepth = [&](std::uint64_t d) {
    of.store(0);
    at.store(d);
  };
  run.search.onPart = [&](unsigned int p, unsigned int n) {
    inPart.store(p);
    of.store(n);
    begun.fetch_add(1);
  };
  std::atomic<bool> over{false};
  std::atomic<bool> landed{false};
  std::atomic<std::uint64_t> askedAt{0};
  std::thread watcher([&] {
    // the move (its depth) and the parts begun when its expansion was seen
    std::optional<std::pair<std::uint64_t, std::uint64_t>> seen;
    while (!over.load()) {
      const std::uint64_t d = at.load();
      const std::uint64_t parts = begun.load();
      const bool ours =
          part < 0 || (of.load() == 3 && inPart.load() == static_cast<unsigned int>(part));
      if (d < from || d + 1 >= ref.levels().size() || !ours) {
        std::this_thread::yield();
        continue;
      }
      const std::uint64_t expands = ref.expands(d);
      // A move made at once, or its first part, expands with no phase told
      // (or the visited wait); a later part's expansion is told as Merging,
      // the level it expands its total. Its merge follows: Merging, with
      // the runs added to the total in a later part.
      const auto expanding = [&] {
        const SlidePhase now = phase.phase.load(std::memory_order_acquire);
        return part <= 0 ? now != SlidePhase::Merging
                         : now == SlidePhase::Merging && phase.total.load() == expands &&
                               phase.done.load() < expands;
      };
      const auto merging = [&] {
        const std::uint64_t total = phase.total.load();
        const std::uint64_t done = phase.done.load();
        return phase.phase.load(std::memory_order_acquire) == SlidePhase::Merging && done < total &&
               (part <= 0 || (total > expands && done >= expands));
      };
      const std::pair<std::uint64_t, std::uint64_t> move{d, parts};
      if (expanding()) {
        seen = move;
      } else if (seen == move && merging()) {
        stop.request(StopKind::Pause);
        // still the same move and part, its merge not done: the pause came inside it
        landed.store(at.load() == d && begun.load() == parts && merging());
        askedAt.store(d);
        return;
      }
      std::this_thread::yield();
    }
  });
  run.levels.watch(run.search);
  const bool found =
      findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, run.search)
          .has_value();
  over.store(true);
  watcher.join();
  run.search.stop = StopToken();
  run.search.phase = nullptr;
  run.search.onDepth = nullptr;
  run.search.onPart = nullptr;
  if (!found && landed.load()) {
    run.depth = askedAt.load();
  }
}

}  // namespace

// The last merge of a move made at once: the level's merge does not hear a
// pause (only an abort), so the move is finished and the search stops
// before the next: saved one move further, nothing to search again, as a
// search stopped between two moves. (Landed from a thread of the case's
// own, pauseInMerge: the merge has no callback.)
TEST_CASE("sliding pause: a pause in the last merge of a move made at once keeps the move",
          "[solve][sliding][pause][parallel][slow]") {
  const ScratchDir scratch("slidepausemerge");
  const std::filesystem::path dir = scratch.path() / "work";
  bool landed = false;
  for (int attempt = 0; attempt < 20 && !landed; attempt++) {
    MergePause run;
    pauseInMerge(dir, -1, 8, run);
    if (!run.depth) {
      continue;
    }
    landed = true;
    INFO("paused in the last merge of the move from " << *run.depth << " moves deep");
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, *run.depth + 1, 1,
                VisitedLeft::AsStopped);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }
  CHECK(landed);
}

// A move made in parts: each part expands the level again and merges what
// falls in its range of keys. A pause in an earlier part's merge lets that
// merge finish, and the next part's expansion hears it: the move is cut
// short, every part with it. A pause in the last part's merge finishes the
// move, as in a move made at once. (Landed as in the last merge of a move
// made at once, pauseInMerge, with onPart saying which part is under way.)
TEST_CASE("sliding pause: a pause in a part's merge cuts the move unless the part is the last",
          "[solve][sliding][pause][parallel][slow]") {
  const ScratchDir scratch("slidepauseparts");
  const std::filesystem::path dir = scratch.path() / "work";
  for (const int part : {0, 2}) {
    bool landed = false;
    for (int attempt = 0; attempt < 20 && !landed; attempt++) {
      MergePause run;
      pauseInMerge(dir, part, 8, run);
      if (!run.depth) {
        continue;
      }
      landed = true;
      INFO("paused in part " << part << "'s merge of the move from " << *run.depth
                             << " moves deep");
      checkPaused(run.search, run.levels.lines, run.progress.load(), dir,
                  part == 2 ? *run.depth + 1 : *run.depth, 3,
                  part == 2 ? VisitedLeft::AsStopped : VisitedLeft::Whole);
      checkCarriedOn(dir, run.levels.lines, run.progress.load());
    }
    CHECK(landed);
  }
}

// A move made in parts paused as its last part begins (onPart): the last
// part's expansion hears it and the move is cut short, though the phase the
// engine tells while a later part expands is Merging.
TEST_CASE("sliding pause: a pause as the last part begins cuts the move",
          "[solve][sliding][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepauselastpart");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = 10;
  REQUIRE(ref.expands(depth) > 4000);
  const StopSource stop;
  std::atomic<std::uint64_t> progress{0};
  SlideSearch first = pauseSearch(dir, 3);
  first.stop = stop.token();
  first.progress = &progress;
  std::uint64_t at = 0;
  bool asked = false;
  first.onDepth = [&](std::uint64_t d) { at = d; };
  first.onPart = [&](unsigned int part, unsigned int of) {
    if (at == depth && part + 1 == of) {
      asked = true;
      stop.request(StopKind::Pause);
    }
  };
  LevelSizes levels;
  levels.watch(first);
  CHECK_FALSE(
      findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first).has_value());
  REQUIRE(asked);
  checkPaused(first, levels.lines, progress.load(), dir, depth, 3, VisitedLeft::Whole);
  checkCarriedOn(dir, levels.lines, progress.load());
}

// The last block (step 1.5). A pause heard as the last block of a move's
// expansion is taken (onGrab, at the grab that takes it) has nothing left to
// cut: the blocks taken are expanded by the threads that took them, the
// expansion is flushed and merged as ever, and the search stops before the
// next move, saved one move further with nothing to search again, its levels
// those of a search stopped between the two moves byte for byte. (It used to
// halt the expansion there and throw the whole move away.) In a move made in
// parts that holds for the last part; a pause as an earlier part's last
// block is taken cuts the move, as the next part's expansion would. The
// pause comes once the merge into the visited sets beside the move is whole
// (pauseAtGrab): one still under way hears it and cuts the move itself (the
// visited wait).
TEST_CASE("sliding pause: a pause as a move's last block is taken keeps the move",
          "[solve][sliding][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepauselastblock");
  const std::filesystem::path dir = scratch.path() / "work";

  SECTION("a move made at once") {
    const std::uint64_t depth = mergingDepth();
    INFO("paused as the last block of the move from " << depth << " moves deep was taken");
    GrabPause run;
    pauseAtGrab(dir, depth, 1, 0, Grab::Last, run);
    REQUIRE(run.asked);
    CHECK(run.waited);
    CHECK(run.passes == 1);
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, depth + 1, 1,
                VisitedLeft::AsStopped);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }

  SECTION("the last part of a move made in parts") {
    const std::uint64_t depth = 10;
    INFO("paused as the last block of the last part of the move from "
         << depth << " moves deep was taken");
    REQUIRE(ref.expands(depth) > 4000);
    GrabPause run;
    pauseAtGrab(dir, depth, 3, 2, Grab::Last, run);
    REQUIRE(run.asked);
    CHECK(run.waited);
    REQUIRE(run.passes == 3);
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, depth + 1, 3,
                VisitedLeft::AsStopped);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }

  SECTION("an earlier part of a move made in parts: the move is cut") {
    const std::uint64_t depth = 10;
    INFO("paused as the last block of the first part of the move from "
         << depth << " moves deep was taken");
    REQUIRE(ref.expands(depth) > 4000);
    GrabPause run;
    pauseAtGrab(dir, depth, 3, 0, Grab::Last, run);
    REQUIRE(run.asked);
    CHECK(run.waited);
    REQUIRE(run.passes == 3);
    // (the merge beside the first part whole: the sets of the search
    // stopped after the move, though the move is cut)
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, depth, 3,
                VisitedLeft::Whole);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }
}

// Picking up after a Continue (SlideSearch::pickingUpSince): the saved
// search is read back and the level that waited to go into the visited sets
// goes in, before any move. A pause while that merge runs keeps nothing of
// it: the saved search stays exactly as it was saved (every file, state.bin
// too), nothing is searched, and the next Continue picks it up again,
// merge and all. A pause as soon as the picking up is done (the run's first
// onDepth) keeps the merge: the search is saved again at the same depth,
// with the level in the visited sets, and the next Continue has nothing to
// merge before its first move. Either way the search carried on ends as one
// never paused.
TEST_CASE("sliding pause: a pause while a saved search is picked up keeps it as it was saved",
          "[solve][sliding][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepausepickup");
  const std::filesystem::path dir = scratch.path() / "work";

  // saved between two moves, `depth` deep, with a level waiting
  auto savedAt = [&](std::uint64_t depth) {
    std::filesystem::remove_all(dir);
    const StopSource stop;
    SlideSearch first = pauseSearch(dir, 1);
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at >= depth) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(
        findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    REQUIRE(first.saved);
    REQUIRE(first.depth == depth);
    return folderFiles(dir);
  };
  // the keys the picking up merges, carried on from `depth` deep (0: it
  // merged nothing, the level going in without a merge)
  auto pickUpKeys = [&](std::uint64_t depth) {
    (void)savedAt(depth);
    std::atomic<std::int64_t> picking{0};
    SlideSearch on = pauseSearch(dir, 1);
    on.pickingUpSince = &picking;
    std::uint64_t keys = 0;
    bool told = true;
    bool searching = false;
    on.onDepth = [&](std::uint64_t) { searching = true; };
    on.onVisitedMerge = [&](std::uint64_t) {
      if (!searching) {
        told = told && picking.load() != 0;
        keys++;
      }
    };
    REQUIRE(
        findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, on).has_value());
    CHECK(on.resumed);
    // (the merge is the picking up's, told while it lasts)
    CHECK(told);
    return keys;
  };
  std::optional<std::uint64_t> depth;
  std::uint64_t keys = 0;
  for (std::uint64_t d = 11; d >= 6 && !depth; d--) {
    keys = pickUpKeys(d);
    if (keys >= 1000) {
      depth = d;
    }
  }
  REQUIRE(depth.has_value());
  const Between& b = ref.between(*depth, 1);

  for (const std::uint64_t stopAt : {std::uint64_t{1}, keys / 2, keys}) {
    INFO("paused at arrangement " << stopAt << " of " << keys << " the picking up merges, "
                                  << *depth << " moves deep");
    const std::map<std::string, std::string> saved = savedAt(*depth);
    const StopSource stop;
    std::atomic<std::int64_t> picking{0};
    SlideSearch second = pauseSearch(dir, 1);
    second.stop = stop.token();
    second.pickingUpSince = &picking;
    std::uint64_t seen = 0;
    bool searching = false;
    second.onDepth = [&](std::uint64_t) { searching = true; };
    second.onVisitedMerge = [&](std::uint64_t) {
      if (!searching && ++seen == stopAt) {
        CHECK(picking.load() != 0);
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, second)
                    .has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    CHECK_FALSE(second.resumed);
    CHECK_FALSE(searching);
    CHECK(seen == stopAt);
    CHECK(picking.load() == 0);
    // nothing kept of the merge: the folder as it was saved, byte for byte
    CHECK(folderFiles(dir) == saved);
    checkCarriedOn(dir, b.levels, b.visited);
  }

  // paused as the picking up ends: the merge is kept
  {
    const std::map<std::string, std::string> saved = savedAt(*depth);
    const StopSource stop;
    std::atomic<std::uint64_t> progress{0};
    SlideSearch second = pauseSearch(dir, 1);
    second.stop = stop.token();
    second.progress = &progress;
    std::uint64_t merged = 0;
    bool searching = false;
    second.onDepth = [&](std::uint64_t at) {
      CHECK(at == *depth);
      searching = true;
      stop.request(StopKind::Pause);
    };
    second.onVisitedMerge = [&](std::uint64_t) { merged++; };
    LevelSizes levels;
    levels.watch(second);
    CHECK_FALSE(findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, second)
                    .has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    CHECK(second.resumed);
    CHECK(second.depth == *depth);
    CHECK(second.visited == b.visited);
    CHECK(merged == keys);
    CHECK(levels.lines.empty());
    // saved again: the visited sets hold the level now
    const std::map<std::string, std::string> now = folderFiles(dir);
    CHECK(now != saved);
    // and the next Continue merges nothing before its first move
    std::uint64_t again = 0;
    bool moved = false;
    std::atomic<std::uint64_t> counted{b.visited};
    SlideSearch third = pauseSearch(dir, 1);
    third.progress = &counted;
    third.onDepth = [&](std::uint64_t) { moved = true; };
    third.onVisitedMerge = [&](std::uint64_t) { again += moved ? 0 : 1; };
    LevelSizes rest;
    rest.watch(third);
    const std::optional<Separation> path =
        findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, third);
    REQUIRE(path.has_value());
    CHECK(third.resumed);
    CHECK(again == 0);
    CHECK(placesAlong(*path) == placesAlong(ref.path()));
    CHECK(third.visited == ref.visited());
    CHECK(counted.load() == ref.visited());
    std::vector<std::string> all = b.levels;
    all.insert(all.end(), rest.lines.begin(), rest.lines.end());
    CHECK(all == ref.levels());
    CHECK(std::filesystem::is_empty(dir));
  }
}
