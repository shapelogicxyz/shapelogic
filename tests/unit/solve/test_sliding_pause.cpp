// SPDX-License-Identifier: GPL-3.0-or-later
// What a pause of the slide search keeps and loses, by the phase of the
// move under way (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, step 1.1):
// the facts the Solver's Pause question is to state; and, from step 1.5, a
// pause as a move's last block is taken, which keeps the move. Each case
// lands a pause in one phase with the search's own callbacks (onDepth,
// onPart, onVisitedMerge, onGrab, the phase tell SlideSearch::phase), never
// by waiting a while, and checks the depth the search is saved at, the files
// its folder holds, the count it keeps, and that carried on it ends with the
// levels, the count and the path of a search never paused.
//
// And the pause at the end of the level under way (step 1.2,
// SolveSession::pauseAtLevelEnd), on the same board through a solve
// session: asked in each of those phases it leaves the search one move
// further, saved as a search stopped between the two moves, with nothing
// to search again; taken back before the level's end it changes nothing;
// beside a save point, a pause, an abort and a disk stop; asked as the
// search already stops at the move's end for a save point, and of a search
// that could not be saved as it stopped there (audit A); and the log's
// lines of a move cut short and of a pause at a move's end (step 1.4).
//
// And the move's numbers (step 1.3): what the level search tells of the move
// under way (SlideMoveTell) says in each of those phases whether a pause
// now would cut it, as the pause then does (SlideSearch::levelCut); the
// visited wait is told with as many threads as the pool has, as a solve
// runs it; and the session's progress has the move (SolveProgress::
// slideMove): its level, how far the pass under way is, which part of how
// many, what a pause would lose.
//
// And audit A's cases (the plan's "Audit A: stages 1 and 2"): a pause at the
// end of every move, carried on each time, and the pause asked and taken
// back beside save points, both to the solve's end; what the progress
// names between two moves (the move a pause at its end stops at); the
// move's time as its own work, not what the search does between two moves;
// and each end's split of its last level kept for the same search across
// the session's runs.
#include "shapelogic/base/error.h"
#include "shapelogic/base/log_line.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/slide_forecast.h"
#include "shapelogic/solve/slide_phase.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_progress.h"
#include "shapelogic/solve/solve_session.h"
#include "shapelogic/solve/solve_session_internal.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_container_properties.hpp>

#include "../scratch_dir.h"
#include "file_size_limit.h"
#include "sliding_test_helpers.h"
#include "solve_session_test_access.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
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
  // (what a pause keeps of a pass it halts, SLIDE-PAUSE-KEEP-WORK-PLAN
  // group D, is checked by the level search as it halts: checkPaused)
  s.proveBlocksKept = true;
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
// state does not name (none: nothing of a move cut short is left but what
// the sidecar beside the state names).
struct SavedView {
  std::array<unsigned int, 2> depth{};
  std::map<std::pair<int, unsigned int>, std::string> levels;
  std::array<std::vector<std::string>, 2> visited;
  std::set<std::string> unnamed;
  // the passes a pause kept of a move made in parts cut short in a later
  // pass (SLIDE-PAUSE-KEEP-WORK-PLAN, group C): the sidecar and the parts
  // it names, none of them in `unnamed`; empty where it names no pass done
  std::set<std::string> partsKept;
  // the runs the sidecar names of the pass a pause halted (group D), none
  // of them in `unnamed`, and whether there is a sidecar at all
  std::set<std::string> runsKept;
  bool sidecar = false;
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
  sliding::detail::SavedParts parts;
  if (sliding::detail::readSavedParts(place, parts)) {
    v.sidecar = true;
    named.insert(std::string(sliding::detail::kPartsFile));
    if (parts.nextPass != 0) {
      v.partsKept.insert(std::string(sliding::detail::kPartsFile));
    }
    for (const auto& part : parts.parts) {
      v.partsKept.insert(part.first);
      CHECK(files.contains(part.first));
    }
    if (parts.blocks) {
      for (const auto* runs : {&parts.blocks->runs, &parts.blocks->oneWay}) {
        for (const auto& run : *runs) {
          v.runsKept.insert(run.first);
          CHECK(files.contains(run.first));
        }
      }
    }
  }
  for (const auto& [name, bytes] : files) {
    if (!named.contains(name) && !v.partsKept.contains(name) && !v.runsKept.contains(name)) {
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

void checkSaved(const std::filesystem::path& dir, std::uint64_t kept, unsigned int parts,
                VisitedLeft visited);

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
  // where the pause halted a pass and kept the blocks it had expanded
  // (SlideSearch::blocksKept), the level search's own check of them found
  // nothing wrong: the runs hold what those blocks reach, and with the rest
  // of the level expanded afresh what the whole pass reaches
  CHECK(paused.blocksKept.has_value() == paused.blocksProof.has_value());
  if (paused.blocksProof) {
    CHECK(paused.blocksProof->checked);
    CHECK(paused.blocksProof->wholeChecked);
    CHECK_THAT(paused.blocksProof->wrong, Catch::Matchers::IsEmpty());
  }
  checkSaved(dir, kept, parts, visited);
  // and what it kept is named by the sidecar beside the state, the runs
  // left in the folder (D.3): where an arrangement was expanded or a pass
  // done, else there is none
  const SavedView saved = savedView(dir);
  const bool named = paused.blocksKept && paused.blocksKept->saved;
  CHECK(named == (paused.blocksKept && (paused.blocksKept->keys != 0 || paused.partsKept != 0)));
  CHECK(saved.sidecar == (named || paused.partsKept != 0));
  CHECK(saved.runsKept.size() ==
        (named ? paused.blocksKept->runs + paused.blocksKept->oneWayRuns : 0));
}

// The folder of a search stopped `kept` moves deep, however it was stopped:
// against the same search stopped between two moves there.
void checkSaved(const std::filesystem::path& dir, std::uint64_t kept, unsigned int parts,
                VisitedLeft visited) {
  Reference& ref = reference();
  const Between& b = ref.between(kept, parts);
  // the folder holds the levels of the search stopped there, byte for
  // byte, and nothing the state does not name: nothing of a move cut short
  // (its runs, its parts) is left, but for the passes done of a move made
  // in parts cut short in a later pass, beside the state
  const SavedView saved = savedView(dir);
  // (parts are kept only by a pause in a later pass, its merge beside the
  // first part whole; the cases that pause there check they are)
  if (!saved.partsKept.empty()) {
    CHECK((visited == VisitedLeft::Whole && parts > 1));
  }
  CHECK(saved.depth == b.saved.depth);
  // (which levels differ, when any does: the end, the level, the bytes)
  std::string differing;
  for (const auto& [level, bytes] : saved.levels) {
    const auto it = b.saved.levels.find(level);
    if (it == b.saved.levels.end() || it->second != bytes) {
      differing += " " + std::string(level.first == 0 ? "start " : "goal ") +
                   std::to_string(level.second) + " (" + std::to_string(bytes.size()) + " bytes, " +
                   (it == b.saved.levels.end() ? std::string("none")
                                               : std::to_string(it->second.size())) +
                   " expected)";
    }
  }
  INFO("levels that differ:" << differing);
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
  // what the search told of the move (SlideSearch::moveTell), and what it
  // told right before the pause was asked
  SlideMoveTell move;
  SlideMoveTell::State told;
  // the lines the search wrote for the log, from whichever thread
  std::mutex logMutex;
  std::vector<std::string> log;
  [[nodiscard]] bool says(const std::string& text) {
    const std::lock_guard<std::mutex> lock(logMutex);
    return std::ranges::any_of(
        log, [&](const std::string& line) { return line.find(text) != std::string::npos; });
  }
};

// With `carriedOn` the run takes up the search saved in `dir` (stopped
// `depth` moves deep), and the move is its first.
// With `keepNothing` the pause keeps nothing of the move (the tests'
// SlideSettings::keepNothing).
void pauseAtGrab(const std::filesystem::path& dir, std::uint64_t depth, unsigned int parts,
                 unsigned int pass, Grab grab, GrabPause& run, bool carriedOn = false,
                 bool keepNothing = false) {
  if (!carriedOn) {
    std::filesystem::remove_all(dir);
  }
  const StopSource stop;
  SlidePhaseProgress phase;
  run.search = pauseSearch(dir, parts);
  run.search.keepNothing = keepNothing;
  run.search.stop = stop.token();
  run.search.progress = &run.progress;
  run.search.phase = &phase;
  run.search.moveTell = &run.move;
  run.search.onLog = [&run](LogLevel, const std::string& line) {
    const std::lock_guard<std::mutex> lock(run.logMutex);
    run.log.push_back(line);
  };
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
      // (and told whole, which it is a moment after its last arrangement:
      // until then the move is told as one a pause would cut, though that
      // merge no longer looks at the stop)
      if (!spinUntil([&] { return run.move.snapshot().visitedWhole; })) {
        waited.store(false);
      }
      passes.store(of.load());
      run.told = run.move.snapshot();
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
  run.search.moveTell = nullptr;
  run.search.onDepth = nullptr;
  run.search.onPart = nullptr;
  run.search.onGrab = nullptr;
  run.search.onLog = nullptr;
}

// What the search told of the move right before a pause was asked, against
// what the pause then did: a move told as one a pause would cut was cut
// short (SlideSearch::levelCut), one told as kept was finished; and the
// pass it was in, the level it expands.
void checkTold(const SlideMoveTell::State& told, const SlideSearch& paused, std::uint64_t depth,
               unsigned int pass, unsigned int passes) {
  CHECK(told.searching);
  CHECK(told.cut == paused.levelCut);
  CHECK(told.pass == pass);
  CHECK(told.passes == passes);
  CHECK(told.total == reference().expands(depth));
  CHECK(told.done <= told.total);
  // the passes before this one are whole, their times kept
  CHECK(told.passesDone == pass - 1);
  // and the levels made before it left their split of their time: an end's
  // last one, in as many passes as it was made
  CHECK(told.split.at(0).passes + told.split.at(1).passes > 0);
  for (const SlideLevelSplit& split : told.split) {
    CHECK(split.passes <= std::max(passes, 1U));
  }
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
    // the pass was halted, wherever it had come to: its blocks done are
    // handed to the save (group D), the merge beside it no part of them
    REQUIRE(first.blocksKept.has_value());
    CHECK(first.blocksKept->pass == 0);
    CHECK(first.blocksKept->blocks <= first.blocksKept->ofBlocks);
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
    // told as expanding, some of the level expanded and blocks left to
    // take: a pause cuts it
    CHECK(run.told.cut);
    CHECK(run.told.stage == SlideMoveStage::Expanding);
    CHECK(run.told.done > 0);
    CHECK(run.told.done < run.told.total);
    checkTold(run.told, run.search, depth, 1, 1);
    // a user's pause, heard by the threads at their next grab: the blocks
    // of the grabs they were in are done, and kept (group D)
    REQUIRE(run.search.blocksKept.has_value());
    CHECK(run.search.blocksKept->blocks > 0);
    CHECK(run.search.blocksKept->blocks < run.search.blocksKept->ofBlocks);
    CHECK(run.search.blocksKept->keys > 0);
    CHECK_FALSE(run.search.blocksKept->next.empty());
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
  // Two threads expand. With a pool of three there is a thread for the
  // merge besides, so the expansion ends while the merge is held. With a
  // pool of two, as many threads as the search has, as a solve session runs
  // it, the pool lends one thread fewer than the search asks for: the merge
  // holds one, the other expands the level alone, and the wait is told all
  // the same (step 1.3: the search used to count an expanding thread that
  // never ran, and told the wait as the expansion, no phase).
  for (const unsigned int cores : {3U, 2U}) {
    INFO("a pool of " << cores << " threads");
    std::filesystem::remove_all(dir);
    ThreadPool pool(cores);
    const StopSource stop;
    std::atomic<std::uint64_t> progress{0};
    SlidePhaseProgress phase;
    SlideMoveTell move;
    SlideSearch first = pauseSearch(dir, 1);
    first.pool = &pool;
    first.stop = stop.token();
    first.progress = &progress;
    first.phase = &phase;
    first.moveTell = &move;
    std::uint64_t at = 0;
    bool searching = false;
    bool waited = false;
    bool asked = false;
    std::uint64_t expanded = 0;
    std::uint64_t before = 0;
    SlideMoveTell::State told;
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
        told = move.snapshot();
        stop.request(StopKind::Pause);
      }
    };
    LevelSizes levels;
    levels.watch(first);
    CHECK_FALSE(findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first)
                    .has_value());
    REQUIRE(asked);
    REQUIRE(waited);
    CHECK(expanded == reference().expands(depth));
    // the move told as waiting for that merge, its level expanded whole, and
    // as one a pause cuts
    CHECK(told.stage == SlideMoveStage::Visited);
    CHECK(told.cut);
    CHECK_FALSE(told.visitedWhole);
    CHECK(told.done == told.total);
    CHECK(told.expandedAt != 0);
    checkTold(told, first, depth, 1, 1);
    // (nothing told once the search has ended)
    CHECK_FALSE(move.snapshot().searching);
    // the whole expansion is what the pause hands its save (group D): every
    // block of the level, every arrangement, and none to go on from
    REQUIRE(first.blocksKept.has_value());
    CHECK(first.blocksKept->blocks == first.blocksKept->ofBlocks);
    CHECK(first.blocksKept->keys == reference().expands(depth));
    CHECK(first.blocksKept->next.empty());
    CHECK(first.blocksKept->runs > 0);
    checkPaused(first, levels.lines, progress.load(), dir, depth, 1, VisitedLeft::Appended);
    checkCarriedOn(dir, levels.lines, progress.load());
  }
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
  // what the search told of the move (SlideSearch::moveTell), and what it
  // told right before the pause was asked
  SlideMoveTell move;
  SlideMoveTell::State told;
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
  run.search.moveTell = &run.move;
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
        run.told = run.move.snapshot();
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
  run.search.moveTell = nullptr;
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
    // told as a move a pause no longer cuts
    CHECK_FALSE(run.told.cut);
    checkTold(run.told, run.search, *run.depth, 1, 1);
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, *run.depth + 1, 1,
                VisitedLeft::AsStopped);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }
  CHECK(landed);
}

// A move made in parts: each part expands the level again and merges what
// falls in its range of keys. A pause in an earlier part's merge lets that
// merge finish, and the next part's expansion hears it: the move is cut
// short, the parts done kept beside the state (group C). A pause in the last part's merge finishes the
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
      // told as cut in an earlier part's merge, as kept in the last part's:
      // what the phase the engine tells (Merging in both) cannot say
      CHECK(run.told.cut == (part != 2));
      checkTold(run.told, run.search, *run.depth, static_cast<unsigned int>(part) + 1, 3);
      checkPaused(run.search, run.levels.lines, run.progress.load(), dir,
                  part == 2 ? *run.depth + 1 : *run.depth, 3,
                  part == 2 ? VisitedLeft::AsStopped : VisitedLeft::Whole);
      // (an earlier part's merge finished, the part kept beside the state)
      CHECK(savedView(dir).partsKept.empty() == (part == 2));
      checkCarriedOn(dir, run.levels.lines, run.progress.load());
    }
    CHECK(landed);
  }
}

// A move made in parts paused as its last part begins (onPart): the last
// part's expansion hears it and the move is cut short (the parts done kept
// beside the state, group C), though the phase the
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
  SlideMoveTell move;
  SlideMoveTell::State told;
  SlideSearch first = pauseSearch(dir, 3);
  first.stop = stop.token();
  first.progress = &progress;
  first.moveTell = &move;
  std::uint64_t at = 0;
  bool asked = false;
  first.onDepth = [&](std::uint64_t d) { at = d; };
  first.onPart = [&](unsigned int part, unsigned int of) {
    if (at == depth && part + 1 == of) {
      asked = true;
      told = move.snapshot();
      stop.request(StopKind::Pause);
    }
  };
  LevelSizes levels;
  levels.watch(first);
  CHECK_FALSE(
      findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, first).has_value());
  REQUIRE(asked);
  // the last part told as begun and expanding, two parts done: a pause cuts
  CHECK(told.cut);
  CHECK(told.stage == SlideMoveStage::Expanding);
  CHECK(told.passesDone == 2);
  CHECK(told.done == 0);
  checkTold(told, first, depth, 3, 3);
  checkPaused(first, levels.lines, progress.load(), dir, depth, 3, VisitedLeft::Whole);
  // (the two parts done kept beside the state, with the sidecar)
  CHECK(savedView(dir).partsKept.size() == 3);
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
    // told as a move a pause no longer cuts: no block left to take, the
    // merge beside it whole
    CHECK_FALSE(run.told.cut);
    checkTold(run.told, run.search, depth, 1, 1);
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
    CHECK_FALSE(run.told.cut);
    checkTold(run.told, run.search, depth, 3, 3);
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
    // (an earlier pass: told as cut though its last block is taken)
    CHECK(run.told.cut);
    checkTold(run.told, run.search, depth, 1, 3);
    // (the merge beside the first part whole: the sets of the search
    // stopped after the move, though the move is cut)
    checkPaused(run.search, run.levels.lines, run.progress.load(), dir, depth, 3,
                VisitedLeft::Whole);
    checkCarriedOn(dir, run.levels.lines, run.progress.load());
  }
}

// Picking up after a Continue (SlideSearch::pickingUpSince): the saved
// search is read back, and the level that waited to go into the visited
// sets is left to the first move, beside whose expansion it goes in as
// every level does (SLIDE-PAUSE-KEEP-WORK-PLAN, group P: before, that merge
// was the picking up's, on one thread, before any move). So nothing is
// merged while the search is picked up, and a pause in the first move does
// what it does in any move, wherever that merge stands:
//  - as the search is carried on, before the move: nothing searched, the
//    level waits still, and the next Continue merges it beside its first move;
//  - in the merge (at its first arrangement, half way, at its last): the
//    move is cut and the level is in the list whole, a set of its own, or
//    part of a merge that came whole; never a merge cut short;
//  - in the visited wait (the level expanded, the merge still under way):
//    the same, the whole expansion lost;
//  - in the expansion once the merge is whole: the move is cut, the merge
//    kept (the sets of the search stopped after the move);
//  - as the move's last block is taken, the merge whole: the move is kept.
// Each time the search carried on ends as one never paused.
TEST_CASE("sliding pause: a pause in the first move after a Continue, wherever the merge that "
          "waited stands",
          "[solve][sliding][pause][keepwork][parallel][slow]") {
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
  // What the merge beside the first move takes, carried on from `depth`
  // deep: its arrangements (0: the level went in without a merge) and how
  // many merges they are. Nothing is merged while the search is picked up,
  // and the picking up is over before that merge begins.
  struct Waiting {
    std::uint64_t keys = 0;
    unsigned int merges = 0;
  };
  auto waitingAt = [&](std::uint64_t depth) {
    (void)savedAt(depth);
    std::atomic<std::int64_t> picking{0};
    SlideSearch on = pauseSearch(dir, 1);
    on.pickingUpSince = &picking;
    Waiting w;
    unsigned int told = 0;
    bool early = false;
    bool asPicking = false;
    on.onDepth = [&](std::uint64_t) { told++; };
    on.onVisitedMerge = [&](std::uint64_t at) {
      early = early || told == 0;
      if (told == 1) {
        asPicking = asPicking || picking.load() != 0;
        w.keys++;
        w.merges += at == 1 ? 1 : 0;
      }
    };
    REQUIRE(
        findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, on).has_value());
    CHECK(on.resumed);
    CHECK_FALSE(early);
    CHECK_FALSE(asPicking);
    return w;
  };
  // the deepest move with a merge of some size beside it and a level of
  // dozens of blocks to expand, the level it makes still among those
  // compared byte for byte (the eleventh: kSameBytesDepth below)
  std::optional<std::uint64_t> found;
  Waiting waiting;
  for (std::uint64_t d = 10; d >= 6 && !found; d--) {
    waiting = waitingAt(d);
    if (waiting.keys >= 1000 && ref.expands(d) > 4000) {
      found = d;
    }
  }
  REQUIRE(found.has_value());
  const std::uint64_t depth = *found;
  const std::uint64_t keys = waiting.keys;
  const Between& b = ref.between(depth, 1);
  const Between& after = ref.between(depth + 1, 1);
  INFO("the first move from " << depth << " moves deep, " << keys << " arrangements in "
                              << waiting.merges << " merges beside it");

  // as the search is carried on, before its first move
  {
    const std::map<std::string, std::string> saved = savedAt(depth);
    const StopSource stop;
    std::atomic<std::uint64_t> progress{0};
    SlideSearch second = pauseSearch(dir, 1);
    second.stop = stop.token();
    second.progress = &progress;
    std::uint64_t merged = 0;
    second.onDepth = [&](std::uint64_t at) {
      CHECK(at == depth);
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
    CHECK_FALSE(second.levelCut);
    CHECK(second.depth == depth);
    CHECK(second.visited == b.visited);
    CHECK(progress.load() == 0);
    CHECK(merged == 0);
    CHECK(levels.lines.empty());
    // saved again as it was: the level waits still
    checkSaved(dir, depth, 1, VisitedLeft::AsStopped);
    CHECK(folderFiles(dir).size() == saved.size());
    // and the next Continue merges it beside its first move
    const Waiting again = [&] {
      Waiting w;
      unsigned int told = 0;
      std::atomic<std::uint64_t> counted{b.visited};
      SlideSearch third = pauseSearch(dir, 1);
      third.progress = &counted;
      third.onDepth = [&](std::uint64_t) { told++; };
      third.onVisitedMerge = [&](std::uint64_t at) {
        if (told == 1) {
          w.keys++;
          w.merges += at == 1 ? 1 : 0;
        }
      };
      LevelSizes rest;
      rest.watch(third);
      const std::optional<Separation> path =
          findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, third);
      REQUIRE(path.has_value());
      CHECK(third.resumed);
      CHECK(placesAlong(*path) == placesAlong(ref.path()));
      CHECK(third.visited == ref.visited());
      CHECK(counted.load() == ref.visited());
      std::vector<std::string> all = b.levels;
      all.insert(all.end(), rest.lines.begin(), rest.lines.end());
      CHECK(all == ref.levels());
      CHECK(std::filesystem::is_empty(dir));
      return w;
    }();
    CHECK(again.keys == keys);
    CHECK(again.merges == waiting.merges);
  }

  // in the merge beside the first move
  for (const std::uint64_t stopAt : {std::uint64_t{1}, keys / 2, keys}) {
    INFO("paused at arrangement " << stopAt << " of " << keys << " that merge takes");
    (void)savedAt(depth);
    const StopSource stop;
    std::atomic<std::int64_t> picking{0};
    std::atomic<std::uint64_t> progress{0};
    SlideMoveTell move;
    SlideSearch second = pauseSearch(dir, 1);
    second.stop = stop.token();
    second.pickingUpSince = &picking;
    second.progress = &progress;
    second.moveTell = &move;
    std::uint64_t seen = 0;
    unsigned int merges = 0;
    bool searching = false;
    SlideMoveTell::State told;
    second.onDepth = [&](std::uint64_t) { searching = true; };
    second.onVisitedMerge = [&](std::uint64_t at) {
      merges += at == 1 && seen < stopAt ? 1 : 0;
      if (++seen == stopAt) {
        // the picking up is over, and the move is told: one a pause cuts
        CHECK(searching);
        CHECK(picking.load() == 0);
        told = move.snapshot();
        stop.request(StopKind::Pause);
      }
    };
    LevelSizes levels;
    levels.watch(second);
    CHECK_FALSE(findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, second)
                    .has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    CHECK(second.resumed);
    CHECK(second.levelCut);
    CHECK(seen == stopAt);
    CHECK(picking.load() == 0);
    CHECK(told.searching);
    CHECK(told.cut);
    CHECK_FALSE(told.visitedWhole);
    CHECK(told.began != 0);
    CHECK(told.total == ref.expands(depth));
    CHECK(second.depth == depth);
    CHECK(second.visited == b.visited);
    CHECK(progress.load() == 0);
    CHECK(levels.lines.empty());
    if (merges == 1) {
      // stopped in its first merge: the level in the list all the same, a
      // set of its own, the other sets as they were
      checkSaved(dir, depth, 1, VisitedLeft::Appended);
    } else {
      // a merge before it came whole: the levels as they were, nothing
      // left of the move or of the merge cut short
      const SavedView saved = savedView(dir);
      CHECK(saved.depth == b.saved.depth);
      CHECK(saved.levels == b.saved.levels);
      CHECK(saved.unnamed.empty());
      CHECK(saved.visited != b.saved.visited);
    }
    checkCarriedOn(dir, b.levels, b.visited);
  }

  // in the visited wait: the level expanded, the merge held at its first
  // arrangement until then
  {
    (void)savedAt(depth);
    const StopSource stop;
    SlidePhaseProgress phase;
    SlideMoveTell move;
    std::atomic<std::uint64_t> progress{0};
    SlideSearch second = pauseSearch(dir, 1);
    second.stop = stop.token();
    second.phase = &phase;
    second.moveTell = &move;
    second.progress = &progress;
    bool held = false;
    bool waited = false;
    SlideMoveTell::State told;
    second.onVisitedMerge = [&](std::uint64_t) {
      if (!std::exchange(held, true)) {
        waited = spinUntil([&] { return phase.phase.load() == SlidePhase::Visited; });
        told = move.snapshot();
        stop.request(StopKind::Pause);
      }
    };
    LevelSizes levels;
    levels.watch(second);
    CHECK_FALSE(findSlidePath(pauseBoard().puz, pauseBoard().pr(), *pauseBoard().start, second)
                    .has_value());
    REQUIRE(held);
    REQUIRE(waited);
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    CHECK(second.resumed);
    CHECK(second.levelCut);
    CHECK(told.stage == SlideMoveStage::Visited);
    CHECK(told.cut);
    CHECK(told.done == told.total);
    CHECK(second.depth == depth);
    CHECK(second.visited == b.visited);
    CHECK(progress.load() == 0);
    CHECK(levels.lines.empty());
    checkSaved(dir, depth, 1, VisitedLeft::Appended);
    checkCarriedOn(dir, b.levels, b.visited);
  }

  // in the expansion, the merge whole: the move cut, the merge kept
  {
    (void)savedAt(depth);
    GrabPause run;
    pauseAtGrab(dir, depth, 1, 0, Grab::First, run, true);
    REQUIRE(run.asked);
    CHECK(run.waited);
    REQUIRE(run.search.outcome == SlideOutcome::Stopped);
    CHECK(run.search.saved);
    CHECK(run.search.resumed);
    CHECK(run.search.levelCut);
    CHECK(run.told.cut);
    CHECK(run.told.visitedWhole);
    CHECK(run.told.total == ref.expands(depth));
    CHECK(run.search.depth == depth);
    CHECK(run.search.visited == b.visited);
    CHECK(run.progress.load() == 0);
    CHECK(run.levels.lines.empty());
    // (what waited was told as it was picked up, and again once it was in)
    CHECK(run.says(" What waited to go into them goes in beside the first move (the "));
    CHECK(run.says("What waited to go into the visited sets of the saved search went in beside "
                   "move " + std::to_string(depth + 1) + ", in "));
    checkSaved(dir, depth, 1, VisitedLeft::Whole);
    checkCarriedOn(dir, b.levels, b.visited);
  }

  // as the move's last block is taken, the merge whole: the move kept
  {
    (void)savedAt(depth);
    GrabPause run;
    pauseAtGrab(dir, depth, 1, 0, Grab::Last, run, true);
    REQUIRE(run.asked);
    CHECK(run.waited);
    REQUIRE(run.search.outcome == SlideOutcome::Stopped);
    CHECK(run.search.saved);
    CHECK(run.search.resumed);
    CHECK_FALSE(run.search.levelCut);
    CHECK_FALSE(run.told.cut);
    CHECK(run.search.depth == depth + 1);
    CHECK(run.search.visited == after.visited);
    CHECK(run.progress.load() == after.visited - b.visited);
    REQUIRE(run.levels.lines.size() == 1);
    CHECK(run.levels.lines.front() == after.levels.back());
    checkSaved(dir, depth + 1, 1, VisitedLeft::AsStopped);
    checkCarriedOn(dir, after.levels, after.visited);
  }
}

// ---------------------------------------------------------------------------
// The pause at the end of the level under way (step 1.2) and the log's lines
// (step 1.4), through a solve session.

namespace {

// The solve of the board of the cases through a session: what a solve's
// options reach of the search of pauseSearch (SessionRun's hook sets the
// rest), with `threads` threads.
SolveOptions pauseSolve(const std::filesystem::path& dir, unsigned int parts,
                        unsigned int threads) {
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = threads;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.parts = parts;
  o.sliding.workDir = dir.string();
  return o;
}

// A call of pauseAtLevelEnd made in one of the search's callbacks, on the
// search's threads, where no check may be made: what the session said right
// before and right after, for the case to check once the run is over.
struct Asked {
  std::atomic<unsigned int> times{0};
  // canWaitAtLevelEnd() before the call
  std::atomic<bool> could{false};
  // the call taken; the reason it was refused for otherwise
  std::atomic<bool> ok{false};
  std::atomic<Errc> refusal{Errc::Internal};
  // the progress after it: a pause at the end pending, the run stopping
  std::atomic<bool> pending{false};
  std::atomic<bool> stopping{false};
};

// A solve session with its slide searches watched
// (SolveSessionTestAccess::onSearch): each search of a run is given the
// case's callbacks beside the session's own, on the search's threads, so
// that a request lands at a point of a move. The case sets them while no
// run is active.
struct SessionRun {
  SessionRun(const Puzzle& board, const SolveOptions& options)
      : puz(board), session(puz, puz.getProblem(0), options) {
    SolveSessionTestAccess::onSearch(session, [this](SlideSearch& search) { watch(search); });
  }
  // The board of the cases, searched as pauseSearch searches it: every set
  // a file as it is made.
  SessionRun(const std::filesystem::path& dir, unsigned int parts, unsigned int threads = 2)
      : SessionRun(pauseBoard().puz, pauseSolve(dir, parts, threads)) {
    everySetAFile = true;
  }

  Puzzle puz;
  SolveSession session;
  bool everySetAFile = false;
  // the threads that expand a level (0: as many as the session's pool has)
  unsigned int expanding = 0;

  // The case's callbacks. onDepth after the session's own; onLevel as a
  // level is whole and told, right before the search tells its end
  // (SlideSearch::onLevelEnd) and looks at its save point; afterLevelEnd
  // right after the session was told that end; setUp as a search is set up,
  // before it begins.
  std::function<void(std::uint64_t)> onDepth;
  std::function<void(unsigned int, unsigned int)> onPart;
  std::function<void(std::size_t, std::size_t)> onGrab;
  std::function<void(std::uint64_t)> onVisitedMerge;
  std::function<void()> onLevel;
  std::function<void()> afterLevelEnd;
  std::function<void()> onHalf;
  std::function<void(SlideSearch&)> setUp;

  // The searches set up so far; of the one under way: whether it has told
  // its depth (before that it prepares or takes a saved search up), the
  // depth it told last, and the phase tell the session gave it.
  std::atomic<unsigned int> searches{0};
  std::atomic<bool> searching{false};
  std::atomic<std::uint64_t> at{0};
  std::atomic<SlidePhaseProgress*> phase{nullptr};
  // The levels told, over every run (written on the search's thread; read
  // between two runs).
  std::vector<std::string> levels;

  void clearCallbacks() {
    onDepth = nullptr;
    onPart = nullptr;
    onGrab = nullptr;
    onVisitedMerge = nullptr;
    onLevel = nullptr;
    afterLevelEnd = nullptr;
    onHalf = nullptr;
    setUp = nullptr;
  }

  // pauseAtLevelEnd(on), from a callback.
  void ask(Asked& a, bool on) {
    a.could.store(session.canWaitAtLevelEnd());
    const Result<void> answer = session.pauseAtLevelEnd(on);
    a.ok.store(answer.has_value());
    if (!answer) {
      a.refusal.store(answer.error().code);
    }
    const SolveProgress p = session.progress();
    a.pending.store(p.slidePauseAtEnd);
    a.stopping.store(p.stage == SolveStage::Stopping);
    a.times.fetch_add(1);
  }

  // The lines the session logged since the last call.
  std::vector<std::string> takeLog() {
    std::vector<std::string> lines;
    for (LogLine& line : session.takeLog()) {
      lines.push_back(std::move(line.text));
    }
    return lines;
  }

 private:
  void watch(SlideSearch& search) {
    searches.fetch_add(1);
    searching.store(false);
    phase.store(search.phase);
    if (everySetAFile) {
      search.memoryLevelBytes = 1;
    }
    if (expanding != 0) {
      search.threads = expanding;
    }
    search.onDepth = [this, told = search.onDepth](std::uint64_t depth) {
      if (told) {
        told(depth);
      }
      at.store(depth);
      searching.store(true);
      if (onDepth) {
        onDepth(depth);
      }
    };
    search.onLevelEnd = [this, told = search.onLevelEnd] {
      if (told) {
        told();
      }
      if (afterLevelEnd) {
        afterLevelEnd();
      }
    };
    search.onLevel = [this, told = search.onLevel](const std::string& line) {
      if (told) {
        told(line);
      }
      levels.push_back(line.substr(0, line.find(", one-way")));
      if (onLevel) {
        onLevel();
      }
    };
    search.onPart = [this, told = search.onPart](unsigned int part, unsigned int of) {
      if (told) {
        told(part, of);
      }
      if (onPart) {
        onPart(part, of);
      }
    };
    search.onGrab = [this, told = search.onGrab](std::size_t end, std::size_t blocks) {
      if (told) {
        told(end, blocks);
      }
      if (onGrab) {
        onGrab(end, blocks);
      }
    };
    search.onVisitedMerge = [this, told = search.onVisitedMerge](std::uint64_t keys) {
      if (told) {
        told(keys);
      }
      if (onVisitedMerge) {
        onVisitedMerge(keys);
      }
    };
    search.onHalf = [this, told = search.onHalf](SlideSearch& half, bool windowed) {
      if (told) {
        told(half, windowed);
      }
      if (onHalf) {
        onHalf();
      }
    };
    if (setUp) {
      setUp(search);
    }
  }
};

// The lines of a log that tell of a pause (step 1.4's two).
std::vector<std::string> pauseLines(const std::vector<std::string>& log) {
  std::vector<std::string> lines;
  for (const std::string& line : log) {
    if (line.starts_with("Paused")) {
      lines.push_back(line);
    }
  }
  return lines;
}

// A pause for the end of the move asked from a callback while the search
// made it: taken, pending from then on, and the search not told as stopping
// (it goes on to the move's end).
void checkAsked(const Asked& asked) {
  CHECK(asked.times.load() == 1);
  CHECK(asked.could.load());
  CHECK(asked.ok.load());
  CHECK(asked.pending.load());
  CHECK_FALSE(asked.stopping.load());
}

// The same taken back.
void checkTakenBack(const Asked& back) {
  CHECK(back.times.load() == 1);
  CHECK(back.ok.load());
  CHECK_FALSE(back.pending.load());
  CHECK_FALSE(back.stopping.load());
}

// The deepest the folder of a search is compared byte for byte. A level's
// merge is made in a part for each 2^16 arrangements its runs come to (a
// part a thread at most), cut at keys taken from the runs' blocks
// (runMerge), and the runs are as the threads happened to take the level's
// blocks: the same arrangements in other bytes. The levels up to the
// eleventh move are merged in one piece (the cases above compare them); the
// thirteenth's comes out in one of three sizes, by whether and where its
// merge was cut.
constexpr std::uint64_t kSameBytesDepth = 11;

// The run of the board's solve paused at the end of a move, as asked: the
// search `kept` moves deep, saved as the search of the cases stopped between
// two moves there (every level and visited set byte for byte, nothing
// else in its folder: nothing to search again; past kSameBytesDepth the
// same levels and sets without their bytes), the run saying that it
// paused there and not at a save point, its start waiting uncounted, and
// the log's line.
void checkPausedAtEnd(SessionRun& run, const std::filesystem::path& dir, std::uint64_t kept,
                      unsigned int parts) {
  Reference& ref = reference();
  const Between& b = ref.between(kept, parts);
  REQUIRE(run.session.state() == SolveState::Paused);
  const SolveProgress p = run.session.progress();
  CHECK(p.pausedAtLevelEnd);
  CHECK_FALSE(p.atSavePoint);
  CHECK_FALSE(p.slidePauseAtEnd);
  CHECK_FALSE(p.slideCanWait);
  CHECK_FALSE(run.session.canWaitAtLevelEnd());
  CHECK(run.session.note().empty());
  const Problem& pr = run.puz.getProblem(0);
  CHECK(pr.getNumAssemblies() == 0);
  REQUIRE(pr.getPending().size() == 1);
  CHECK_FALSE(pr.getPending()[0].counted);
  CHECK(pr.getSearchDepth() == kept);
  CHECK(pr.getSearched() == b.visited);
  CHECK(run.levels == b.levels);
  if (kept <= kSameBytesDepth) {
    checkSaved(dir, kept, parts, VisitedLeft::AsStopped);
  } else {
    const SavedView saved = savedView(dir);
    CHECK(saved.depth == b.saved.depth);
    CHECK(saved.unnamed.empty());
    const auto named = [](const SavedView& view) {
      std::vector<std::pair<int, unsigned int>> levels;
      for (const auto& [level, bytes] : view.levels) {
        levels.push_back(level);
      }
      return levels;
    };
    CHECK(named(saved) == named(b.saved));
    for (std::size_t end = 0; end < 2; end++) {
      CHECK(saved.visited.at(end).size() == b.saved.visited.at(end).size());
    }
  }
  CHECK(pauseLines(run.takeLog()) ==
        std::vector<std::string>{"Paused at the end of move " + std::to_string(kept) +
                                 ", as asked: nothing to search again."});
}

// The board's solve at its end, however often it was paused on the way:
// the path, the count and the levels of a search never paused, and nothing
// left in the work folder. (`everyLevelTold` off after a stop for the disk,
// which comes before its level is told.)
void checkFinished(SessionRun& run, const std::filesystem::path& dir,
                   bool everyLevelTold = true) {
  Reference& ref = reference();
  REQUIRE(run.session.state() == SolveState::Finished);
  const SolveProgress p = run.session.progress();
  CHECK_FALSE(p.pausedAtLevelEnd);
  CHECK_FALSE(p.atSavePoint);
  CHECK_FALSE(p.slidePauseAtEnd);
  const Problem& pr = run.puz.getProblem(0);
  CHECK(pr.getPending().empty());
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Separation* path = pr.getSavedSolution(0).getDisassembly();
  REQUIRE(path != nullptr);
  CHECK(path->getMoves() == ref.path().getMoves());
  CHECK(placesAlong(*path) == placesAlong(ref.path()));
  CHECK(pr.getSearched() == ref.visited());
  if (everyLevelTold) {
    CHECK(run.levels == ref.levels());
  }
  CHECK(std::filesystem::is_empty(dir));
}

// Carries the paused solve on to its end, nothing asked of it.
void carryOn(SessionRun& run, const std::filesystem::path& dir, bool everyLevelTold = true) {
  run.clearCallbacks();
  REQUIRE(run.session.resume().has_value());
  run.session.wait();
  checkFinished(run, dir, everyLevelTold);
  CHECK(pauseLines(run.takeLog()).empty());
}

}  // namespace

// The time of a move cut short, as the log's line says it (step 1.4).
TEST_CASE("sliding pause: the time a cut move had run, in the log's words",
          "[solve][sliding][pause]") {
  using session_detail::spanWords;
  CHECK(spanWords(0) == "less than a second");
  CHECK(spanWords(999) == "less than a second");
  CHECK(spanWords(1000) == "1 s");
  CHECK(spanWords(45999) == "45 s");
  CHECK(spanWords(60000) == "1 min");
  CHECK(spanWords(3599999) == "59 min");
  CHECK(spanWords(3600000) == "1 h");
  CHECK(spanWords(5520000) == "1 h 32 min");
  CHECK(spanWords(std::uint64_t{1234} * 3600000 + 5 * 60000) == "1,234 h 5 min");
}

// The pause at the end of the move under way (SolveSession::pauseAtLevelEnd).
// Asked in any phase of a move in which a plain pause loses the move or a
// part of it (the cases above), it loses nothing: the search goes on to the
// move's end and stops there, saved one move further than a pause would
// leave it, byte for byte the search stopped between the two moves; the run
// ends paused and says it paused there (pausedAtLevelEnd), the log has the
// line of step 1.4, and carried on the solve ends as one never paused.
TEST_CASE("sliding pause: a pause asked for the end of the move keeps the move, in every phase",
          "[solve][sliding][session][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepauseend");
  const std::filesystem::path dir = scratch.path() / "work";

  SECTION("in the expansion, at the end of its first grab") {
    const std::uint64_t depth = mergingDepth();
    INFO("asked in the move from " << depth << " moves deep");
    SessionRun run(dir, 1);
    Asked asked;
    std::atomic<bool> claimed{false};
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == depth && !claimed.exchange(true)) {
        run.ask(asked, true);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(asked);
    checkPausedAtEnd(run, dir, depth + 1, 1);
    carryOn(run, dir);
  }

  SECTION("in the visited wait") {
    const std::uint64_t depth = mergingDepth();
    INFO("asked in the move from " << depth << " moves deep");
    // two threads expand, of a pool of three, so that the expansion ends
    // while the merge into the visited sets is held, and the wait is told
    // (as in the visited wait's case above)
    SessionRun run(dir, 1, 3);
    run.expanding = 2;
    Asked asked;
    std::atomic<bool> held{false};
    std::atomic<bool> waited{false};
    run.onVisitedMerge = [&](std::uint64_t) {
      if (run.searching.load() && run.at.load() == depth && !held.exchange(true)) {
        waited.store(
            spinUntil([&] { return run.phase.load()->phase.load() == SlidePhase::Visited; }));
        run.ask(asked, true);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    CHECK(waited.load());
    checkAsked(asked);
    checkPausedAtEnd(run, dir, depth + 1, 1);
    carryOn(run, dir);
  }

  // (the merge has no callback: the case's thread watches the phase the
  // session's search tells, as pauseInMerge does, and tries again when the
  // merge was done before the pause was asked for)
  SECTION("in the move's last merge") {
    bool landed = false;
    for (int attempt = 0; attempt < 20 && !landed; attempt++) {
      std::filesystem::remove_all(dir);
      SessionRun run(dir, 1);
      REQUIRE(run.session.start().has_value());
      // the move whose expansion was seen, and the one the pause was asked in
      std::optional<std::uint64_t> seen;
      std::optional<std::uint64_t> askedIn;
      while (isActive(run.session.state()) && !askedIn) {
        const SlidePhaseProgress* phase = run.phase.load();
        const std::uint64_t d = run.at.load();
        if (phase == nullptr || !run.searching.load() || d < 8 || d > 10) {
          std::this_thread::yield();
          continue;
        }
        const auto merging = [&] {
          return phase->phase.load() == SlidePhase::Merging &&
                 phase->done.load() < phase->total.load();
        };
        if (phase->phase.load() != SlidePhase::Merging) {
          seen = d;
        } else if (seen == d && merging()) {
          REQUIRE(run.session.pauseAtLevelEnd(true).has_value());
          askedIn = d;
          // still the same move, its merge not done: asked inside it
          landed = run.at.load() == d && merging();
        }
        std::this_thread::yield();
      }
      run.session.wait();
      if (!landed) {
        // (asked for after the merge, or never: the run paused a move
        // later, or went through)
        run.session.abort();
        continue;
      }
      INFO("asked in the last merge of the move from " << *askedIn << " moves deep");
      checkPausedAtEnd(run, dir, *askedIn + 1, 1);
      carryOn(run, dir);
    }
    CHECK(landed);
  }

  SECTION("in a move made in parts") {
    const std::uint64_t depth = 10;
    REQUIRE(ref.expands(depth) > 4000);
    // as its first part begins, at the end of a grab of its middle part,
    // as its last part begins
    for (const unsigned int part : {0U, 1U, 2U}) {
      INFO("asked in part " << part << " of the move from " << depth << " moves deep");
      std::filesystem::remove_all(dir);
      SessionRun run(dir, 3);
      Asked asked;
      std::atomic<unsigned int> inPart{0};
      std::atomic<unsigned int> of{0};
      std::atomic<bool> claimed{false};
      run.onDepth = [&](std::uint64_t) { of.store(0); };
      run.onPart = [&](unsigned int p, unsigned int n) {
        inPart.store(p);
        of.store(n);
        if (part != 1 && run.at.load() == depth && p == part) {
          run.ask(asked, true);
        }
      };
      run.onGrab = [&](std::size_t, std::size_t) {
        if (part == 1 && run.at.load() == depth && of.load() == 3 && inPart.load() == 1 &&
            !claimed.exchange(true)) {
          run.ask(asked, true);
        }
      };
      REQUIRE(run.session.start().has_value());
      run.session.wait();
      checkAsked(asked);
      checkPausedAtEnd(run, dir, depth + 1, 3);
      carryOn(run, dir);
    }
  }

  // The level's end comes right after the level is told (onLevel): a pause
  // asked for there is taken at once, and one asked for as the search tells
  // its new depth (onDepth, earlier in the same end) too.
  SECTION("as the move's level is whole, right before its end") {
    const std::uint64_t depth = mergingDepth();
    for (const bool atDepth : {false, true}) {
      INFO("asked at the end of the move from " << depth << " moves deep, "
                                                << (atDepth ? "as its depth is told"
                                                            : "as its level is told"));
      std::filesystem::remove_all(dir);
      SessionRun run(dir, 1);
      Asked asked;
      if (atDepth) {
        run.onDepth = [&](std::uint64_t d) {
          if (d == depth + 1) {
            run.ask(asked, true);
          }
        };
      } else {
        run.onLevel = [&] {
          if (run.at.load() == depth + 1) {
            run.ask(asked, true);
          }
        };
      }
      REQUIRE(run.session.start().has_value());
      run.session.wait();
      checkAsked(asked);
      checkPausedAtEnd(run, dir, depth + 1, 1);
      carryOn(run, dir);
    }
  }

  // Picking up after a Continue: until the search has read itself back and
  // tells its depth there is no level under way whose end a pause could
  // wait for, and the call is refused (the Solver shows no such choice
  // then); from its first word of its depth on it is taken, and the run
  // pauses at the end of its first move.
  SECTION("while a saved search is picked up: refused, then taken as its first move begins") {
    const std::uint64_t depth = 10;
    SessionRun run(dir, 1);
    Asked first;
    run.onDepth = [&](std::uint64_t d) {
      if (d == depth) {
        run.ask(first, true);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(first);
    checkPausedAtEnd(run, dir, depth, 1);

    // as the search is set up; at the run's first word of its depth
    // (nothing is merged while the saved search is picked up: the level
    // that waited goes into the visited sets beside the first move)
    Asked early;
    Asked begun;
    std::atomic<unsigned int> mergedEarly{0};
    run.clearCallbacks();
    run.setUp = [&](SlideSearch&) { run.ask(early, true); };
    run.onVisitedMerge = [&](std::uint64_t) {
      if (!run.searching.load()) {
        mergedEarly.fetch_add(1);
      }
    };
    run.onDepth = [&](std::uint64_t) {
      if (begun.times.load() == 0) {
        run.ask(begun, true);
      }
    };
    REQUIRE(run.session.resume().has_value());
    run.session.wait();
    CHECK(mergedEarly.load() == 0);
    CHECK(early.times.load() == 1);
    CHECK_FALSE(early.could.load());
    CHECK_FALSE(early.ok.load());
    CHECK(early.refusal.load() == Errc::Unsupported);
    CHECK_FALSE(early.pending.load());
    CHECK_FALSE(early.stopping.load());
    checkAsked(begun);
    checkPausedAtEnd(run, dir, depth + 1, 1);
    carryOn(run, dir);
  }

  // The level that waited as the search was saved goes into the visited
  // sets beside the first move after a Continue (SLIDE-PAUSE-KEEP-WORK-PLAN,
  // group P): asked in that merge, the pause is taken as in any move's, and
  // the run pauses at the end of its first move, the merge whole.
  SECTION("after a Continue, in the merge of the level that waited beside the first move") {
    const std::uint64_t depth = mergingDepth();
    INFO("asked in the move from " << depth << " moves deep");
    SessionRun run(dir, 1);
    Asked first;
    run.onDepth = [&](std::uint64_t d) {
      if (d == depth) {
        run.ask(first, true);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(first);
    checkPausedAtEnd(run, dir, depth, 1);

    Asked merging;
    run.clearCallbacks();
    run.onVisitedMerge = [&](std::uint64_t) {
      if (run.searching.load() && run.at.load() == depth && merging.times.load() == 0) {
        run.ask(merging, true);
      }
    };
    REQUIRE(run.session.resume().has_value());
    run.session.wait();
    checkAsked(merging);
    checkPausedAtEnd(run, dir, depth + 1, 1);
    carryOn(run, dir);
  }
}

// Taken back before the move's end, the pause changes nothing: the search
// goes on past the end as if it had never been asked, and the solve ends in
// one run with the path, the count and the levels of a search never paused,
// and no line of a pause in its log. (Nothing was asked of a token until the
// level's end, so nothing had to be reset: decision 0004.)
TEST_CASE("sliding pause: a pause for the end of the move taken back changes nothing",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepauseback");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  INFO("asked in the move from " << depth << " moves deep");
  SessionRun run(dir, 1);
  Asked asked;
  Asked back;
  std::mutex grabs;
  std::atomic<bool> claimed{false};

  SECTION("taken back as the move's last block is taken") {
    // (asked at the end of the first grab that ends; were that the one that
    // takes the last block, asked and taken back there)
    run.onGrab = [&](std::size_t end, std::size_t blocks) {
      if (run.at.load() != depth) {
        return;
      }
      const std::lock_guard<std::mutex> lock(grabs);
      if (asked.times.load() == 0) {
        run.ask(asked, true);
      }
      if (end == blocks && back.times.load() == 0) {
        run.ask(back, false);
      }
    };
  }

  SECTION("taken back as the move's level is whole, right before its end") {
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == depth && !claimed.exchange(true)) {
        run.ask(asked, true);
      }
    };
    run.onLevel = [&] {
      if (run.at.load() == depth + 1) {
        run.ask(back, false);
      }
    };
  }

  REQUIRE(run.session.start().has_value());
  run.session.wait();
  checkAsked(asked);
  checkTakenBack(back);
  checkFinished(run, dir);
  CHECK(pauseLines(run.takeLog()).empty());
}

// Asked and taken back from another thread all through the solve, as the
// Solver's buttons would: whenever the run pauses it paused at a move's end,
// saved as the search stopped between two moves there, and the solve carried
// on each time ends as one never paused. One pause is made sure of: the
// search waits, as it tells its depth nine moves deep, until the other
// thread has asked and leaves the pause asked for.
TEST_CASE("sliding pause: a pause for the end of the move asked and taken back from another thread",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepausetoggle");
  const std::filesystem::path dir = scratch.path() / "work";
  SessionRun run(dir, 1);
  std::atomic<bool> over{false};
  std::atomic<bool> wanted{false};
  std::atomic<bool> holding{false};
  std::atomic<bool> waited{true};
  // answers that cannot be: a refusal other than "no level under way"
  // (between two runs: no run active) or, taken back, "no run active"
  std::atomic<unsigned int> wrong{0};
  std::atomic<std::uint64_t> calls{0};
  run.onDepth = [&](std::uint64_t d) {
    if (d == 9 && !wanted.exchange(true) && !spinUntil([&] { return holding.load(); })) {
      waited.store(false);
    }
  };
  std::thread other([&] {
    while (!over.load()) {
      const Result<void> on = run.session.pauseAtLevelEnd(true);
      if (!on && on.error().code != Errc::Unsupported && on.error().code != Errc::InvalidState) {
        wrong.fetch_add(1);
      }
      calls.fetch_add(1);
      if (on && wanted.load() && !holding.load()) {
        // left asked for: the search, held in onDepth, goes on to its end
        holding.store(true);
        while (!over.load() && isActive(run.session.state())) {
          std::this_thread::yield();
        }
        continue;
      }
      // (what the Solver reads between two clicks)
      (void)run.session.progress();
      (void)run.session.canWaitAtLevelEnd();
      const Result<void> off = run.session.pauseAtLevelEnd(false);
      if (!off && off.error().code != Errc::InvalidState) {
        wrong.fetch_add(1);
      }
      std::this_thread::yield();
    }
  });
  // (joined whatever a check below does)
  struct Joined {
    std::atomic<bool>& over;
    std::thread& thread;
    Joined(std::atomic<bool>& flag, std::thread& t) : over(flag), thread(t) {}
    Joined(const Joined&) = delete;
    Joined& operator=(const Joined&) = delete;
    ~Joined() {
      over.store(true);
      if (thread.joinable()) {
        thread.join();
      }
    }
  };
  const Joined joined(over, other);
  unsigned int pauses = 0;
  std::uint64_t before = 0;
  REQUIRE(run.session.start().has_value());
  for (;;) {
    run.session.wait();
    if (run.session.state() != SolveState::Paused) {
      break;
    }
    pauses++;
    const std::uint64_t kept = run.puz.getProblem(0).getSearchDepth();
    INFO("pause " << pauses << ", " << kept << " moves deep");
    CHECK(kept > before);
    before = kept;
    checkPausedAtEnd(run, dir, kept, 1);
    if (pauses > 20 || !run.session.resume().has_value()) {
      break;
    }
  }
  over.store(true);
  other.join();
  INFO(pauses << " pauses, " << calls.load() << " calls");
  CHECK(waited.load());
  CHECK(holding.load());
  CHECK(pauses >= 1);
  CHECK(wrong.load() == 0);
  checkFinished(run, dir);
}

// Beside a save point asked for meanwhile (the app's journal asks for one to
// save a solve as it runs, and carries the solve on when the run says it
// paused there, atSavePoint). The pause for the move's end is the user's:
// the run says pausedAtLevelEnd and not atSavePoint, so nobody carries it
// on. Taken back, the save point is still asked for (nothing resets a
// token), and the search stops at the move's end for it: atSavePoint.
TEST_CASE("sliding pause: a pause for the end of the move beside a save point asked for",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepausejournal");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  INFO("asked in the move from " << depth << " moves deep");
  SessionRun run(dir, 1);
  Asked asked;
  Asked back;
  std::atomic<bool> claimed{false};
  run.onGrab = [&](std::size_t, std::size_t) {
    if (run.at.load() == depth && !claimed.exchange(true)) {
      run.session.pauseAtSavePoint();
      run.ask(asked, true);
    }
  };

  SECTION("the run says it paused at the move's end") {
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(asked);
    checkPausedAtEnd(run, dir, depth + 1, 1);
  }

  SECTION("taken back, the search stops there for the save point") {
    run.onLevel = [&] {
      if (run.at.load() == depth + 1) {
        run.ask(back, false);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(asked);
    checkTakenBack(back);
    REQUIRE(run.session.state() == SolveState::Paused);
    const SolveProgress p = run.session.progress();
    CHECK(p.atSavePoint);
    CHECK_FALSE(p.pausedAtLevelEnd);
    CHECK(run.puz.getProblem(0).getSearchDepth() == depth + 1);
    CHECK(run.levels == reference().between(depth + 1, 1).levels);
    checkSaved(dir, depth + 1, 1, VisitedLeft::AsStopped);
    // (the journal's stop, which the user did not ask for: no line)
    CHECK(pauseLines(run.takeLog()).empty());
  }

  carryOn(run, dir);
}

// The pause for the move's end asked for while the search already stops at
// a move's end for a save point (the journal's was asked for before the move
// ended; the session was told the move's end with no pause wished for, and
// the search stops there and saves itself, which deep in a long search takes
// a while: the run is told as searching meanwhile, and says a pause can
// wait). The call is taken and the wish kept, and the stop under way is the
// user's pause from then on: the run says pausedAtLevelEnd and not
// atSavePoint, so the journal does not carry it on, and the log has the
// pause's line. Taken back before the search has come back, the stop is the
// save point's again. (Audit A, finding 1: the call was taken, the run said
// atSavePoint, and the pause was dropped. Landed right after the session is
// told the move's end, before the search looks at its save point.)
TEST_CASE("sliding pause: a pause for the end of the move asked as the search stops there for a save point",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepauselate");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  INFO("the save point asked for as the move from " << depth << " moves deep ends");
  SessionRun run(dir, 1);
  Asked asked;
  Asked back;
  std::atomic<bool> journal{false};
  std::atomic<bool> claimed{false};
  run.onDepth = [&](std::uint64_t at) {
    if (at == depth + 1 && !journal.exchange(true)) {
      run.session.pauseAtSavePoint();
    }
  };

  SECTION("the run says it paused at the move's end") {
    run.afterLevelEnd = [&] {
      if (journal.load() && !claimed.exchange(true)) {
        run.ask(asked, true);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(asked);
    checkPausedAtEnd(run, dir, depth + 1, 1);
  }

  SECTION("taken back before the search has come back, it stopped for the save point") {
    run.afterLevelEnd = [&] {
      if (journal.load() && !claimed.exchange(true)) {
        run.ask(asked, true);
        run.ask(back, false);
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(asked);
    checkTakenBack(back);
    REQUIRE(run.session.state() == SolveState::Paused);
    const SolveProgress p = run.session.progress();
    CHECK(p.atSavePoint);
    CHECK_FALSE(p.pausedAtLevelEnd);
    CHECK(run.puz.getProblem(0).getSearchDepth() == depth + 1);
    CHECK(run.levels == reference().between(depth + 1, 1).levels);
    checkSaved(dir, depth + 1, 1, VisitedLeft::AsStopped);
    CHECK(pauseLines(run.takeLog()).empty());
  }

  carryOn(run, dir);
}

// The search that cannot save itself as it stops at the move's end. With its
// disk full from its first write on (SlideSearch::failWriteAt) and its
// levels in memory, so that the save as it stops is its first write, nothing
// of it is kept, and its start is searched again from the first move. With a
// save after every level and the disk full only as the move ends (no file
// may grow past a few bytes, FileSizeLimit: the state the stop writes
// cannot be written), it is left as it was last saved while it ran, at the
// move before, and the move is made again. Either way a run that stopped
// there for the pause wished for is paused, and the user's: never
// atSavePoint, whoever asked for a save point as well. But it does not say
// pausedAtLevelEnd, which promises that nothing is searched again, and the
// log has no line of the pause: only the search's own, of how it is saved or
// that it could not be. The save point's own stop is as it was: the run says
// atSavePoint, and whoever asked carries it on.
TEST_CASE("sliding pause: a search that could not be saved at the end of the move does not say nothing is searched again",
          "[solve][sliding][session][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepauseunsaved");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = 8;
  bool wished = false;
  bool journal = false;
  bool lastSave = false;
  SECTION("the pause wished for alone") { wished = true; }
  SECTION("the pause wished for beside a save point") {
    wished = true;
    journal = true;
  }
  SECTION("a save point alone") { journal = true; }
#ifndef _WIN32
  SECTION("the pause wished for, the search left as it was last saved while it ran") {
    wished = true;
    lastSave = true;
  }
#endif
  SessionRun run(pauseBoard().puz, pauseSolve(dir, 1, 2));
  // (left as it was last saved: every set a file as it is made, so that a
  // save writes its state alone)
  run.everySetAFile = lastSave;
  run.setUp = [&](SlideSearch& s) {
    if (lastSave) {
      s.autosaveFloorSeconds = 0;
      s.autosaveEveryLevel = true;
    } else {
      s.failWriteAt = 1;
    }
  };
  Asked asked;
  std::atomic<bool> claimed{false};
  run.onDepth = [&](std::uint64_t at) {
    if (at == depth && !claimed.exchange(true)) {
      if (journal) {
        run.session.pauseAtSavePoint();
      }
      if (wished) {
        run.ask(asked, true);
      }
    }
  };
#ifndef _WIN32
  // the disk full as that move's level is whole, right before its end is
  // told and the search stops there
  std::optional<FileSizeLimit> full;
  run.onLevel = [&] {
    if (lastSave && run.at.load() == depth && !full) {
      full.emplace(16);
    }
  };
#endif
  REQUIRE(run.session.start().has_value());
  run.session.wait();
#ifndef _WIN32
  REQUIRE(full.has_value() == lastSave);
  full.reset();
#endif
  if (wished) {
    checkAsked(asked);
  }
  REQUIRE(run.session.state() == SolveState::Paused);
  const SolveProgress p = run.session.progress();
  CHECK_FALSE(p.pausedAtLevelEnd);
  CHECK(p.atSavePoint == !wished);
  const Problem& pr = run.puz.getProblem(0);
  REQUIRE(pr.getPending().size() == 1);
  CHECK_FALSE(pr.getPending()[0].counted);
  const std::vector<std::string> log = run.takeLog();
  CHECK(pauseLines(log).empty());
  if (lastSave) {
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& line) {
      return line.starts_with("The search stopped and is saved") &&
             line.find("as it was last saved while it ran") != std::string::npos;
    }));
    // the search as the save after the move before left it
    const SavedView saved = savedView(dir);
    CHECK(saved.depth == ref.between(depth - 1, 1).saved.depth);
  } else {
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& line) {
      return line.starts_with("The search stopped, and could not be saved");
    }));
    CHECK(std::filesystem::is_empty(dir));
  }

  // carried on with room on the disk, what was not saved is searched again
  // (the start from its first move, or the move the last save did not
  // have), to the path of a solve never paused
  run.clearCallbacks();
  REQUIRE(run.session.resume().has_value());
  run.session.wait();
  REQUIRE(run.session.state() == SolveState::Finished);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Separation* path = pr.getSavedSolution(0).getDisassembly();
  REQUIRE(path != nullptr);
  CHECK(path->getMoves() == ref.path().getMoves());
  CHECK(placesAlong(*path) == placesAlong(ref.path()));
  CHECK(pauseLines(run.takeLog()).empty());
  CHECK(std::filesystem::is_empty(dir));
}

// A pause (solve.pause) asked for while the pause for the move's end waits
// wins and cuts the move short, as a pause does (decision 0034): the search
// is saved at the move before, the run does not say pausedAtLevelEnd, and
// the log says which move was cut, and after how long (step 1.4), "at
// shutdown" when the pause said so. Asked for once the move's end has taken
// the pause, it cuts nothing: the search is saved at the move's end all the
// same, and the log says so, though the run paused for more than one reason
// and so does not say pausedAtLevelEnd.
TEST_CASE("sliding pause: a pause while the pause for the end of the move waits cuts the move",
          "[solve][sliding][session][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepausewins");
  const std::filesystem::path dir = scratch.path() / "work";

  // a move made in parts, as its first part begins, before any block of it
  // is expanded: the landing of the expansion's case above
  SECTION("while it waits, the move is cut and the log says so") {
    for (const PauseReason why : {PauseReason::Asked, PauseReason::Shutdown}) {
      const std::uint64_t depth = 9;
      INFO("paused in the move from " << depth << " moves deep"
                                      << (why == PauseReason::Shutdown ? ", at shutdown" : ""));
      REQUIRE(ref.expands(depth) > 4000);
      std::filesystem::remove_all(dir);
      SessionRun run(dir, 3);
      Asked asked;
      run.onPart = [&](unsigned int part, unsigned int) {
        if (run.at.load() == depth && part == 0) {
          run.ask(asked, true);
          run.session.pause(why);
        }
      };
      REQUIRE(run.session.start().has_value());
      run.session.wait();
      checkAsked(asked);
      REQUIRE(run.session.state() == SolveState::Paused);
      const SolveProgress p = run.session.progress();
      CHECK_FALSE(p.pausedAtLevelEnd);
      CHECK_FALSE(p.atSavePoint);
      CHECK_FALSE(p.slidePauseAtEnd);
      const Problem& pr = run.puz.getProblem(0);
      REQUIRE(pr.getPending().size() == 1);
      CHECK(pr.getSearchDepth() == depth);
      CHECK(pr.getSearched() == ref.between(depth, 3).visited);
      CHECK(run.levels == ref.between(depth, 3).levels);
      checkSaved(dir, depth, 3, VisitedLeft::Appended);
      const std::vector<std::string> lines = pauseLines(run.takeLog());
      REQUIRE(lines.size() == 1);
      // (the time the move had run when the pause was asked for, in the
      // words of spanWords: cut as it began, less than a second but on a
      // machine held up meanwhile)
      INFO(lines.front());
      CHECK(lines.front().starts_with("Paused: move " + std::to_string(depth + 1) + " cut short" +
                                      (why == PauseReason::Shutdown ? " at shutdown" : "") +
                                      " after "));
      CHECK(lines.front().ends_with(", to be searched again at Continue."));
      carryOn(run, dir);
    }
  }

  SECTION("once the move's end has taken the pause, nothing is cut") {
    const std::uint64_t depth = mergingDepth();
    std::filesystem::remove_all(dir);
    SessionRun run(dir, 1);
    Asked asked;
    std::atomic<bool> claimed{false};
    std::atomic<bool> stopping{false};
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == depth && !claimed.exchange(true)) {
        run.ask(asked, true);
      }
    };
    run.afterLevelEnd = [&] {
      if (run.at.load() == depth + 1) {
        // the pause taken: the run is pausing, and a pause cannot wait
        // for a move's end any more
        const SolveProgress p = run.session.progress();
        stopping.store(p.stage == SolveStage::Stopping && p.pausing && p.slidePauseAtEnd &&
                       !p.slideCanWait);
        run.session.pause();
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    checkAsked(asked);
    CHECK(stopping.load());
    REQUIRE(run.session.state() == SolveState::Paused);
    const SolveProgress p = run.session.progress();
    CHECK_FALSE(p.pausedAtLevelEnd);
    CHECK_FALSE(p.atSavePoint);
    const Problem& pr = run.puz.getProblem(0);
    REQUIRE(pr.getPending().size() == 1);
    CHECK(pr.getSearchDepth() == depth + 1);
    CHECK(pr.getSearched() == ref.between(depth + 1, 1).visited);
    CHECK(run.levels == ref.between(depth + 1, 1).levels);
    checkSaved(dir, depth + 1, 1, VisitedLeft::AsStopped);
    CHECK(pauseLines(run.takeLog()) ==
          std::vector<std::string>{"Paused at the end of move " + std::to_string(depth + 1) +
                                   ", as asked: nothing to search again."});
    carryOn(run, dir);
  }
}

// An abort while the pause for the move's end waits, or once the move's end
// has taken it, wins: the search is thrown away, and the pause goes with the
// run: the next solve of the problem runs to its end.
TEST_CASE("sliding pause: an abort while the pause for the end of the move waits throws the search away",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepauseabort");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  SessionRun run(dir, 1);
  Asked asked;
  std::atomic<bool> claimed{false};

  SECTION("while it waits") {
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == depth && !claimed.exchange(true)) {
        run.ask(asked, true);
        SolveSessionTestAccess::requestAbort(run.session);
      }
    };
  }

  SECTION("once the move's end has taken it") {
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == depth && !claimed.exchange(true)) {
        run.ask(asked, true);
      }
    };
    run.afterLevelEnd = [&] {
      if (run.at.load() == depth + 1) {
        SolveSessionTestAccess::requestAbort(run.session);
      }
    };
  }

  REQUIRE(run.session.start().has_value());
  run.session.wait();
  run.session.abort();
  checkAsked(asked);
  CHECK(run.session.state() == SolveState::Idle);
  const SolveProgress p = run.session.progress();
  CHECK_FALSE(p.pausedAtLevelEnd);
  CHECK_FALSE(p.atSavePoint);
  CHECK_FALSE(p.slidePauseAtEnd);
  CHECK_FALSE(p.slideCanWait);
  const Problem& pr = run.puz.getProblem(0);
  CHECK(pr.getSolveState() == ProblemState::Unsolved);
  CHECK(pr.getPending().empty());
  CHECK(std::filesystem::is_empty(dir));
  CHECK(pauseLines(run.takeLog()).empty());

  // solved again: nothing of the pause is left
  run.clearCallbacks();
  run.levels.clear();
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  checkFinished(run, dir);
  CHECK(pauseLines(run.takeLog()).empty());
}

// The disk full at the move's end the pause waits for: the search stops
// for the disk there (before it looks at its save point), and the run ends
// paused for the disk, which the user is to see: not pausedAtLevelEnd, the
// disk's note, no line of a pause. (The disk is made full as the move's
// depth is told, on the search's thread: SlideSearch::pretendDiskBytes.)
TEST_CASE("sliding pause: out of disk at the end of the move the pause waits for is a disk stop",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepausedisk");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  SessionRun run(dir, 1);
  Asked asked;
  std::atomic<bool> claimed{false};
  std::atomic<SlideSearch*> search{nullptr};
  run.setUp = [&](SlideSearch& s) { search.store(&s); };
  run.onGrab = [&](std::size_t, std::size_t) {
    if (run.at.load() == depth && !claimed.exchange(true)) {
      run.ask(asked, true);
    }
  };
  run.onDepth = [&](std::uint64_t d) {
    if (d == depth + 1) {
      search.load()->pretendDiskBytes = 1;
    }
  };
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  checkAsked(asked);
  REQUIRE(run.session.state() == SolveState::Paused);
  const SolveProgress p = run.session.progress();
  CHECK_FALSE(p.pausedAtLevelEnd);
  CHECK_FALSE(p.atSavePoint);
  CHECK_FALSE(p.slidePauseAtEnd);
  CHECK(run.session.slideDiskStop().has_value());
  CHECK(run.session.note().find("The disk is nearly full") != std::string::npos);
  const Problem& pr = run.puz.getProblem(0);
  REQUIRE(pr.getPending().size() == 1);
  // nothing lost: the search is saved at the move's end (the stop for the
  // disk comes before the level is told)
  CHECK(pr.getSearchDepth() == depth + 1);
  CHECK(run.levels == reference().between(depth, 1).levels);
  CHECK(pauseLines(run.takeLog()).empty());
  // carried on with room again, it ends as ever (the pause went with the run)
  carryOn(run, dir, false);
}

// A pause (solve.pause) in a half of a path (a search with a window of
// levels, once its two ends met): the half's move under way is cut as any
// search's is, and the log says so without a number (the halves' moves are
// not the search's). Landed as pauseAtGrab lands its first grab: at the end
// of the first grab of a half's move to end, in a level of more blocks than
// the threads that expand it can have taken by then (one thread, and the
// one that merges into the visited sets first), the other held at the end
// of its own grab until the pause is asked, so that blocks are left to take.
TEST_CASE("sliding pause: a pause in a half of a path cuts the half's move, and the log says so",
          "[solve][sliding][session][window][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepausehalf");
  const std::filesystem::path dir = scratch.path() / "work";
  SolveOptions options = pauseSolve(dir, 1, 2);
  options.sliding.window = 3;
  SessionRun run(pauseBoard().puz, options);
  run.everySetAFile = true;
  run.expanding = 1;
  std::atomic<unsigned int> halves{0};
  // of the move under way: a grab of it has ended, and the thread whose
  // grab ended first has asked for the pause or left the move alone
  std::atomic<bool> begun{false};
  std::atomic<bool> decided{false};
  std::atomic<bool> asked{false};
  std::atomic<bool> waited{true};
  // the progress told a move under way in the half (it tells none: a
  // half's moves are not timed)
  std::atomic<bool> moveTold{false};
  const auto nextMove = [&] {
    decided.store(false);
    begun.store(false);
  };
  run.onHalf = [&] {
    halves.fetch_add(1);
    nextMove();
  };
  run.onLevel = nextMove;
  run.onGrab = [&](std::size_t, std::size_t blocks) {
    if (halves.load() == 0 || asked.load()) {
      return;
    }
    if (!begun.exchange(true)) {
      if (blocks > 2 * sliding::detail::kBlocksPerGrab) {
        moveTold.store(run.session.progress().slideMove.has_value());
        run.session.pause();
        asked.store(true);
      }
      decided.store(true);
    } else if (!spinUntil([&] { return decided.load(); })) {
      waited.store(false);
    }
  };
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  REQUIRE(asked.load());
  CHECK(waited.load());
  CHECK_FALSE(moveTold.load());
  REQUIRE(run.session.state() == SolveState::Paused);
  const SolveProgress p = run.session.progress();
  CHECK_FALSE(p.pausedAtLevelEnd);
  CHECK_FALSE(p.atSavePoint);
  REQUIRE(run.puz.getProblem(0).getPending().size() == 1);
  CHECK(pauseLines(run.takeLog()) ==
        std::vector<std::string>{"Paused: a move of the path's halves cut short, to be searched "
                                 "again at Continue."});

  // carried on: the fewest moves, as ever (the path is the halves', not the
  // one a search that keeps its levels traces back)
  run.clearCallbacks();
  REQUIRE(run.session.resume().has_value());
  run.session.wait();
  REQUIRE(run.session.state() == SolveState::Finished);
  const Problem& pr = run.puz.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Separation* path = pr.getSavedSolution(0).getDisassembly();
  REQUIRE(path != nullptr);
  CHECK(path->getMoves() == ref.path().getMoves());
  CHECK(pauseLines(run.takeLog()).empty());
  CHECK(std::filesystem::is_empty(dir));
}

// ---------------------------------------------------------------------------
// The move's numbers in the session's progress (step 1.3).

namespace {

// What every told move holds: a time left has its basis and a basis its
// time, what a pause loses is the move's time or nothing where it keeps
// nothing, and no more than that where it keeps the move's work (D.8), and
// the pass under way is one of the level's.
void checkMoveShape(const SlideMove& m) {
  CHECK(m.leftMs.has_value() == (m.leftFrom != SlideLeftFrom::None));
  // (never "nothing left" of a move under way)
  CHECK((!m.leftMs.has_value() || *m.leftMs > 0));
  if (m.kept.has_value()) {
    CHECK(m.cut);
    CHECK(m.lostMs <= m.runningMs);
    CHECK(m.kept->workMs >= m.runningMs);
  } else {
    CHECK(m.lostMs == (m.cut ? m.runningMs : 0));
  }
  CHECK(m.done <= m.total);
  CHECK(m.part <= m.parts);
  // between two moves nothing runs, and no time to a move's end is told
  if (m.part == 0) {
    CHECK(m.runningMs == 0);
    CHECK_FALSE(m.cut);
    CHECK_FALSE(m.leftMs.has_value());
  } else {
    CHECK_FALSE(m.made);
  }
}

// The run paused by a pause asked while its move was told as one a pause
// would cut, or as one it would keep: saved at the move before, the log
// saying the move was cut short, or one move further with no such line.
void checkPausedNow(SessionRun& run, std::uint64_t depth, bool cut) {
  REQUIRE(run.session.state() == SolveState::Paused);
  const SolveProgress p = run.session.progress();
  CHECK_FALSE(p.pausedAtLevelEnd);
  // (no move is told once the run has ended)
  CHECK_FALSE(p.slideMove.has_value());
  CHECK(run.puz.getProblem(0).getSearchDepth() == (cut ? depth : depth + 1));
  const std::vector<std::string> lines = pauseLines(run.takeLog());
  if (cut) {
    REQUIRE(lines.size() == 1);
    CHECK(lines.front().starts_with("Paused: move " + std::to_string(depth + 1) + " cut short"));
  } else {
    CHECK(lines.empty());
  }
}

}  // namespace

// The progress of a sliding run tells the move its search has under way
// (SolveProgress::slideMove): the move's number, the level it expands and
// how far the pass under way is through it, and whether a pause now would
// cut it, with the time that would lose. Asked from the search's callbacks
// at the points of a move, and each time a pause asked right there does
// what the progress said it would.
TEST_CASE("sliding pause: the progress tells the move under way and what a pause would lose",
          "[solve][sliding][session][pause][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepausemove");
  const std::filesystem::path dir = scratch.path() / "work";

  SECTION("between two moves, in the expansion, and once its last block is taken") {
    const std::uint64_t depth = mergingDepth();
    INFO("the move from " << depth << " moves deep");
    SessionRun run(dir, 1);
    // (written on the search's threads, read once the run has ended)
    std::vector<std::pair<std::uint64_t, SolveProgress>> between;
    SolveProgress first;
    SolveProgress last;
    std::atomic<bool> claimed{false};
    std::atomic<bool> asked{false};
    std::atomic<bool> settled{true};
    run.onDepth = [&](std::uint64_t d) { between.emplace_back(d, run.session.progress()); };
    run.onGrab = [&](std::size_t end, std::size_t blocks) {
      if (run.at.load() != depth) {
        return;
      }
      if (!claimed.exchange(true)) {
        first = run.session.progress();
      }
      if (end == blocks && !asked.exchange(true)) {
        // no block left to take; once the merge into the visited sets
        // beside the move is whole, a pause no longer cuts it
        if (!spinUntil([&] {
              const SolveProgress p = run.session.progress();
              return p.slideMove.has_value() && !p.slideMove->cut;
            })) {
          settled.store(false);
        }
        last = run.session.progress();
        run.session.pause();
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    REQUIRE(asked.load());
    CHECK(settled.load());

    // between two moves: before the search's first, the move to come; as a
    // move ends (the search not past its end yet), that move, made. Nothing
    // under way: no time run, nothing a pause would cut, no time left told
    REQUIRE(between.size() == depth + 2);
    for (const auto& [d, p] : between) {
      INFO("as the search was " << d << " moves deep");
      REQUIRE(p.slideMove.has_value());
      const SlideMove& m = *p.slideMove;
      checkMoveShape(m);
      CHECK(m.made == (d != 0));
      CHECK(m.level == (d != 0 ? d : 1));
      CHECK(m.runningMs == 0);
      CHECK_FALSE(m.cut);
      CHECK(m.lostMs == 0);
      CHECK(m.done == 0);
      CHECK(m.total == 0);
      CHECK(m.part == 0);
      CHECK(m.parts == 0);
      CHECK(m.leftFrom == SlideLeftFrom::None);
      CHECK(m.canWait == p.slideCanWait);
      CHECK_FALSE(m.pauseAtEnd);
    }
    // (a pause can wait for a move's end from the first move on)
    CHECK(between.front().second.slideMove->canWait);

    // in the expansion, blocks left to take: a pause cuts the move, and
    // keeps its work so far (a work folder: D.8), its time this run's
    REQUIRE(first.slideMove.has_value());
    {
      const SlideMove& m = *first.slideMove;
      checkMoveShape(m);
      CHECK(m.level == depth + 1);
      CHECK_FALSE(m.made);
      // (the move's own time: counted from where it began, not from the
      // end of the move before as the times kept with the problem are)
      CHECK(m.runningMs <= first.slideLevelRunningMs);
      CHECK(m.cut);
      REQUIRE(m.kept.has_value());
      CHECK(m.kept->workMs == m.runningMs);
      CHECK(m.lostMs <= m.runningMs);
      CHECK(m.total == ref.expands(depth));
      CHECK(m.done > 0);
      CHECK(m.done < m.total);
      CHECK(m.part == 1);
      CHECK(m.parts == 1);
      CHECK(m.canWait);
    }

    // its last block taken, the merge beside it whole: only its last merge
    // is left, and a pause loses nothing
    REQUIRE(last.slideMove.has_value());
    {
      const SlideMove& m = *last.slideMove;
      checkMoveShape(m);
      CHECK(m.level == depth + 1);
      CHECK_FALSE(m.cut);
      CHECK(m.lostMs == 0);
      CHECK(m.total == ref.expands(depth));
      CHECK(m.part == 1);
      CHECK(m.parts == 1);
    }
    // and the pause asked there kept the move
    checkPausedNow(run, depth, false);
    carryOn(run, dir);
    CHECK_FALSE(run.session.progress().slideMove.has_value());
  }

  // The session's own pool has as many threads as its search: the wait is
  // told all the same (it was told as the expansion, no phase, the search
  // counting an expanding thread the pool never lent).
  SECTION("in the visited wait, with the session's own pool") {
    const std::uint64_t depth = mergingDepth();
    INFO("the move from " << depth << " moves deep");
    SessionRun run(dir, 1);
    SolveProgress seen;
    std::atomic<bool> held{false};
    std::atomic<bool> waited{false};
    run.onVisitedMerge = [&](std::uint64_t) {
      if (run.searching.load() && run.at.load() == depth && !held.exchange(true)) {
        waited.store(spinUntil(
            [&] { return run.session.progress().slidePhase == SlidePhase::Visited; }));
        seen = run.session.progress();
        run.session.pause();
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    REQUIRE(held.load());
    REQUIRE(waited.load());
    CHECK(seen.slidePhase == SlidePhase::Visited);
    REQUIRE(seen.slideMove.has_value());
    const SlideMove& m = *seen.slideMove;
    checkMoveShape(m);
    CHECK(m.level == depth + 1);
    // the whole level expanded, which a pause keeps; it throws away the
    // merge beside it, which began with the move
    CHECK(m.cut);
    CHECK(m.kept.has_value());
    CHECK(m.lostMs == m.runningMs);
    CHECK(m.total == ref.expands(depth));
    CHECK(m.done == m.total);
    checkPausedNow(run, depth, true);
    carryOn(run, dir);
  }

  SECTION("a move made in parts") {
    const std::uint64_t depth = 10;
    INFO("the move from " << depth << " moves deep");
    REQUIRE(ref.expands(depth) > 4000);
    SessionRun run(dir, 3);
    std::array<SolveProgress, 3> began;
    SolveProgress later;
    SolveProgress last;
    std::atomic<unsigned int> passNow{0};
    std::atomic<unsigned int> passes{0};
    std::atomic<bool> claimed{false};
    std::atomic<bool> asked{false};
    std::atomic<bool> settled{true};
    run.onPart = [&](unsigned int part, unsigned int of) {
      passNow.store(part);
      if (run.at.load() == depth && of == 3) {
        passes.store(of);
        began.at(part) = run.session.progress();
      }
    };
    run.onGrab = [&](std::size_t end, std::size_t blocks) {
      if (run.at.load() != depth || passes.load() != 3) {
        return;
      }
      // the second part's expansion, at the end of its first grab
      if (passNow.load() == 1 && !claimed.exchange(true)) {
        later = run.session.progress();
      }
      // the last part's last block taken
      if (passNow.load() == 2 && end == blocks && !asked.exchange(true)) {
        if (!spinUntil([&] {
              const SolveProgress p = run.session.progress();
              return p.slideMove.has_value() && !p.slideMove->cut;
            })) {
          settled.store(false);
        }
        last = run.session.progress();
        run.session.pause();
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    REQUIRE(passes.load() == 3);
    REQUIRE(asked.load());
    CHECK(settled.load());
    // as each part began: which part of how many, nothing of the level
    // expanded in it yet, and a pause cuts the move, the last part's too
    for (unsigned int part = 0; part < 3; part++) {
      INFO("as part " << part << " began");
      REQUIRE(began.at(part).slideMove.has_value());
      const SlideMove& m = *began.at(part).slideMove;
      checkMoveShape(m);
      CHECK(m.level == depth + 1);
      CHECK(m.part == part + 1);
      CHECK(m.parts == 3);
      CHECK(m.done == 0);
      CHECK(m.total == ref.expands(depth));
      CHECK(m.cut);
      // (what a pause keeps: the parts done, nothing yet of this one, so
      // nothing to flush)
      REQUIRE(m.kept.has_value());
      CHECK((m.kept->bytes > 0) == (part > 0));
      CHECK(m.lostMs == 0);
    }
    // a later part's expansion: the phase the engine tells is Merging (its
    // work is told with the merge it ends in), and the move says what it is:
    // the level expanded again, a pause cutting the move
    REQUIRE(later.slideMove.has_value());
    CHECK(later.slidePhase == SlidePhase::Merging);
    {
      const SlideMove& m = *later.slideMove;
      checkMoveShape(m);
      CHECK(m.part == 2);
      CHECK(m.parts == 3);
      CHECK(m.done > 0);
      CHECK(m.done <= m.total);
      CHECK(m.total == ref.expands(depth));
      CHECK(m.cut);
      REQUIRE(m.kept.has_value());
      CHECK(m.kept->bytes > 0);
      CHECK(m.lostMs <= m.runningMs);
    }
    // the last part's last block taken: a pause keeps the move
    REQUIRE(last.slideMove.has_value());
    {
      const SlideMove& m = *last.slideMove;
      checkMoveShape(m);
      CHECK(m.part == 3);
      CHECK(m.parts == 3);
      CHECK_FALSE(m.cut);
      CHECK(m.lostMs == 0);
    }
    checkPausedNow(run, depth, false);
    carryOn(run, dir);
  }
}

// ---------------------------------------------------------------------------
// Audit A's cases (the plan's "Audit A: stages 1 and 2").

// After a Continue the level that waited to go into the visited sets is
// merged beside the first move, not while the saved search is picked up
// (SLIDE-PAUSE-KEEP-WORK-PLAN, group P), so the progress tells it as the
// move's: no picking up any more, the move under way, one a pause cuts
// while that merge runs, with the move's whole time to lose, the merge's
// with it (it began with the move); in the visited wait the phase is told,
// the merge's arrangements of those it has to take. And the pause asked
// there cuts the move, as the progress said.
TEST_CASE("sliding pause: the progress tells the first move after a Continue with the merge that "
          "waited beside it",
          "[solve][sliding][session][pause][keepwork][parallel][slow]") {
  Reference& ref = reference();
  const ScratchDir scratch("slidepausepickupmove");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = mergingDepth();
  INFO("the move from " << depth << " moves deep");
  SessionRun run(dir, 1);

  // paused between two moves, the level that left the newest two waiting
  run.onDepth = [&](std::uint64_t d) {
    if (d == depth) {
      run.session.pause();
    }
  };
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  REQUIRE(run.session.state() == SolveState::Paused);
  REQUIRE(run.puz.getProblem(0).getSearchDepth() == depth);
  CHECK(pauseLines(run.takeLog()).empty());

  // carried on: as the search tells its depth, in the merge beside its
  // first move, and in the visited wait (the merge held until the other
  // thread has expanded the level), where the pause is asked
  run.clearCallbacks();
  SolveProgress atStart;
  SolveProgress inMerge;
  SolveProgress inWait;
  std::atomic<bool> started{false};
  std::atomic<bool> held{false};
  std::atomic<bool> waited{false};
  std::atomic<std::uint64_t> heldMs{0};
  run.onDepth = [&](std::uint64_t) {
    if (!started.exchange(true)) {
      atStart = run.session.progress();
    }
  };
  run.onVisitedMerge = [&](std::uint64_t) {
    if (run.searching.load() && run.at.load() == depth && !held.exchange(true)) {
      const auto from = std::chrono::steady_clock::now();
      inMerge = run.session.progress();
      waited.store(
          spinUntil([&] { return run.session.progress().slidePhase == SlidePhase::Visited; }));
      // (a while in it, so that the time a pause would lose can be told
      // from none)
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      heldMs.store(static_cast<std::uint64_t>(
          std::chrono::duration_cast<std::chrono::milliseconds>(
              std::chrono::steady_clock::now() - from)
              .count()));
      inWait = run.session.progress();
      run.session.pause();
    }
  };
  REQUIRE(run.session.resume().has_value());
  run.session.wait();
  REQUIRE(started.load());
  REQUIRE(held.load());
  REQUIRE(waited.load());

  // picked up, about to make its first move: nothing under way yet
  CHECK_FALSE(atStart.slidePickingUp);
  REQUIRE(atStart.slideMove.has_value());
  checkMoveShape(*atStart.slideMove);
  CHECK(atStart.slideMove->level == depth + 1);
  CHECK(atStart.slideMove->part == 0);
  CHECK_FALSE(atStart.slideMove->cut);
  CHECK(atStart.slideMove->lostMs == 0);

  // in the merge of the level that waited: the first move, not the picking
  // up, and a pause cuts it, keeping what it expanded
  CHECK_FALSE(inMerge.slidePickingUp);
  REQUIRE(inMerge.slideMove.has_value());
  {
    const SlideMove& m = *inMerge.slideMove;
    checkMoveShape(m);
    CHECK(m.level == depth + 1);
    CHECK_FALSE(m.made);
    CHECK(m.cut);
    CHECK(m.kept.has_value());
    CHECK(m.lostMs <= m.runningMs);
    CHECK(m.total == ref.expands(depth));
    CHECK(m.part == 1);
    CHECK(m.parts == 1);
  }

  // in the visited wait: the whole level expanded, the merge told, and a
  // pause keeps the expansion and loses the merge, which began with the
  // move: its time
  CHECK_FALSE(inWait.slidePickingUp);
  CHECK(inWait.slidePhase == SlidePhase::Visited);
  CHECK(inWait.slidePhaseTotal > 0);
  CHECK(inWait.slidePhaseDone < inWait.slidePhaseTotal);
  REQUIRE(inWait.slideMove.has_value());
  {
    const SlideMove& m = *inWait.slideMove;
    checkMoveShape(m);
    CHECK(m.level == depth + 1);
    CHECK(m.cut);
    CHECK(m.kept.has_value());
    CHECK(m.lostMs == m.runningMs);
    // (the merge began with the move: held in it for so long, the move has
    // run no less; a millisecond for the two clocks' rounding)
    CHECK(m.lostMs + 1 >= heldMs.load());
    CHECK(m.lostMs >= 30);
    CHECK(m.total == ref.expands(depth));
    CHECK(m.done == m.total);
  }
  checkPausedNow(run, depth, true);
  carryOn(run, dir);
}

namespace {

// What a solve came to.
struct SolveEnd {
  unsigned int moves = 0;
  std::vector<int> places;
  std::uint64_t searched = 0;
};

SolveEnd solveEnd(const Puzzle& puz) {
  const Problem& pr = puz.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Separation* path = pr.getSavedSolution(0).getDisassembly();
  REQUIRE(path != nullptr);
  return SolveEnd{path->getMoves(), placesAlong(*path), pr.getSearched()};
}

// The solve of the cases' board never paused.
SolveEnd neverPaused(const SolveOptions& o) {
  Puzzle puz = pauseBoard().puz;
  SolveSession s(puz, puz.getProblem(0), o);
  SolveSessionTestAccess::onSearch(s, [](SlideSearch& search) { search.memoryLevelBytes = 1; });
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  return solveEnd(puz);
}

}  // namespace

// A pause for the end of the move in every run, each run carried on, to the
// solve's end: every run gets exactly one move further and says it paused
// at the move's end, and the solve ends with the path and the count of a
// solve never paused. Made at once, in parts, and with the old levels moved
// to an offload folder after every level.
TEST_CASE("sliding pause: paused at the end of every move and carried on, the solve loses nothing",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepauseeverymove");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "off";
  unsigned int parts = 1;
  bool offload = false;
  bool slowCopies = false;
  SECTION("made at once") {}
  SECTION("made in two parts") { parts = 2; }
  SECTION("with an offload folder, the old levels moved after every level") { offload = true; }
  SECTION("with an offload folder, its copies under way as the search stops") {
    offload = true;
    slowCopies = true;
  }
  SolveOptions o = pauseSolve(dir, parts, 2);
  const SolveOptions plain = pauseSolve(scratch.path() / "ref", parts, 2);
  if (offload) {
    // (the search never makes the folder itself: a share that is gone)
    std::filesystem::create_directories(off);
    o.sliding.offload.dir = off.string();
    o.sliding.offload.sameDiskOk = true;
    o.sliding.offload.pace = slowCopies ? OffloadPace::Free : OffloadPace::EachLevel;
    // (a slow link: a copy is under way at most of the stops)
    o.sliding.offload.bytesPerSecond = slowCopies ? 200000 : 0;
  }
  const SolveEnd ref = neverPaused(plain);

  Puzzle puz = pauseBoard().puz;
  SolveSession s(puz, puz.getProblem(0), o);
  std::atomic<bool> askedThisRun{false};
  std::atomic<bool> took{false};
  SolveSessionTestAccess::onSearch(s, [&](SlideSearch& search) {
    search.memoryLevelBytes = 1;
    search.onDepth = [&, told = search.onDepth](std::uint64_t depth) {
      told(depth);
      if (!askedThisRun.exchange(true)) {
        took.store(s.pauseAtLevelEnd(true).has_value());
      }
    };
  });
  std::uint64_t depth = 0;
  unsigned int runs = 0;
  // the most files the offload folder held as a run ended paused
  std::size_t offloaded = 0;
  for (;;) {
    askedThisRun.store(false);
    took.store(false);
    REQUIRE((runs == 0 ? s.start() : s.resume()).has_value());
    s.wait();
    runs++;
    REQUIRE(runs < 40);
    INFO("run " << runs << ", from " << depth << " moves deep");
    REQUIRE(took.load());
    if (s.state() == SolveState::Finished) {
      break;
    }
    REQUIRE(s.state() == SolveState::Paused);
    const SolveProgress p = s.progress();
    CHECK(p.pausedAtLevelEnd);
    CHECK_FALSE(p.atSavePoint);
    const std::uint64_t now = puz.getProblem(0).getSearchDepth();
    CHECK(now == depth + 1);
    depth = now;
    if (offload && std::filesystem::exists(off)) {
      std::size_t files = 0;
      for (const auto& e : std::filesystem::recursive_directory_iterator(off)) {
        files += e.is_regular_file() ? 1 : 0;
      }
      offloaded = std::max(offloaded, files);
    }
  }
  if (offload && !slowCopies) {
    // (levels were moved there: the stops met the offload folder in use;
    // over the slow link a copy may never be done before its run stops)
    CHECK(offloaded > 0);
  }
  const SolveEnd end = solveEnd(puz);
  CHECK(end.moves == ref.moves);
  CHECK(end.places == ref.places);
  CHECK(end.searched == ref.searched);
  CHECK(runs >= 10);
}

// For the sanitizers: while the solve runs, one thread asks for the pause at
// the move's end and takes it back over and over, reading the progress
// between, and another asks for save points as the crash recovery copy
// does; every run that ends paused is carried on. Every run that paused for
// either gets at least a move further, no run says both, no progress says
// work lost where a pause cuts nothing, and the solve ends with the path
// and the count of a solve never paused.
TEST_CASE("sliding pause: the pause at the move's end asked and taken back beside save points, to the end",
          "[solve][sliding][session][pause][parallel][slow]") {
  const ScratchDir scratch("slidepausestorm");
  const std::filesystem::path dir = scratch.path() / "work";
  const SolveEnd ref = neverPaused(pauseSolve(scratch.path() / "ref", 1, 2));

  Puzzle puz = pauseBoard().puz;
  SolveSession s(puz, puz.getProblem(0), pauseSolve(dir, 1, 2));
  SolveSessionTestAccess::onSearch(s, [](SlideSearch& search) { search.memoryLevelBytes = 1; });
  std::atomic<bool> over{false};
  std::atomic<unsigned int> bothTold{0};
  std::atomic<unsigned int> lostWhileNotCut{0};
  std::atomic<unsigned int> nothingLeft{0};
  std::atomic<unsigned int> toldBetween{0};
  std::thread user([&] {
    unsigned int n = 0;
    while (!over.load()) {
      (void)s.pauseAtLevelEnd(n % 3 != 2);
      const SolveProgress p = s.progress();
      if (p.pausedAtLevelEnd && p.atSavePoint) {
        bothTold.fetch_add(1);
      }
      if (p.slideMove && !p.slideMove->cut && p.slideMove->lostMs != 0) {
        lostWhileNotCut.fetch_add(1);
      }
      // (a move under way never has 0 ms left; between two moves no time
      // runs and none is told)
      if (p.slideMove && p.slideMove->leftMs && *p.slideMove->leftMs == 0) {
        nothingLeft.fetch_add(1);
      }
      if (p.slideMove && p.slideMove->part == 0 &&
          (p.slideMove->runningMs != 0 || p.slideMove->leftMs.has_value())) {
        toldBetween.fetch_add(1);
      }
      n++;
      std::this_thread::sleep_for(std::chrono::microseconds(200 + (n * 37) % 900));
    }
  });
  std::thread journal([&] {
    unsigned int n = 0;
    while (!over.load()) {
      s.pauseAtSavePoint();
      n++;
      std::this_thread::sleep_for(std::chrono::milliseconds(3 + (n * 7) % 40));
    }
  });
  std::uint64_t depth = 0;
  unsigned int runs = 0;
  unsigned int atEnd = 0;
  unsigned int atSave = 0;
  bool further = true;
  for (;;) {
    const Result<void> began = runs == 0 ? s.start() : s.resume();
    if (!began) {
      break;
    }
    s.wait();
    runs++;
    if (s.state() != SolveState::Paused || runs > 400) {
      break;
    }
    const SolveProgress p = s.progress();
    atEnd += p.pausedAtLevelEnd ? 1 : 0;
    atSave += p.atSavePoint ? 1 : 0;
    const std::uint64_t now = puz.getProblem(0).getSearchDepth();
    // (a run that stopped at a level's end is a level further)
    further = further && now > depth;
    depth = now;
  }
  over.store(true);
  user.join();
  journal.join();
  INFO(runs << " runs, " << atEnd << " paused at a move's end, " << atSave << " at a save point");
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(further);
  CHECK(bothTold.load() == 0);
  CHECK(lostWhileNotCut.load() == 0);
  CHECK(nothingLeft.load() == 0);
  CHECK(toldBetween.load() == 0);
  CHECK(atEnd + atSave == runs - 1);
  const SolveEnd end = solveEnd(puz);
  CHECK(end.moves == ref.moves);
  CHECK(end.places == ref.places);
  CHECK(end.searched == ref.searched);
}

// The boundary between two moves (audit A, finding 4). As a move is whole
// the search is not past its end yet: it saves itself, writes sets, waits
// for its offload folder, and only then looks whether to stop there. A
// pause wished for the move's end is taken at that end, so the progress
// names that move (made) until the search goes on, never the next one, which
// would not be made: "Pausing at the end of move <slideMove.level>" is
// true whenever it is read. (It named the next move from the moment the
// level was whole.)
TEST_CASE("sliding pause: between two moves the progress names the move a pause at its end stops at",
          "[solve][sliding][session][pause][parallel]") {
  const ScratchDir scratch("slidepauseboundary");
  const std::filesystem::path dir = scratch.path() / "work";

  SECTION("asked in a move: its end is where the run pauses, and what is named there") {
    SessionRun run(dir, 1);
    std::atomic<bool> asked{false};
    Asked taken;
    SolveProgress askedIn;
    SolveProgress atEnd;
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == 8 && !asked.exchange(true)) {
        // (the ninth move expands: the progress names it)
        run.ask(taken, true);
        askedIn = run.session.progress();
      }
    };
    run.onDepth = [&](std::uint64_t depth) {
      if (depth == 9) {
        // the ninth move is whole, the session not told its end yet: the
        // pause is pending, and will be taken in a moment
        atEnd = run.session.progress();
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    REQUIRE(run.session.state() == SolveState::Paused);
    CHECK(run.session.progress().pausedAtLevelEnd);
    CHECK(run.puz.getProblem(0).getSearchDepth() == 9);
    checkAsked(taken);
    REQUIRE(askedIn.slideMove.has_value());
    CHECK(askedIn.slideMove->level == 9);
    CHECK_FALSE(askedIn.slideMove->made);
    CHECK(askedIn.slideMove->part == 1);
    // at the move's end: the pause waits for the end of move 9, which is
    // made; not of move 10, which this run does not make
    CHECK(atEnd.slidePauseAtEnd);
    REQUIRE(atEnd.slideMove.has_value());
    {
      const SlideMove& m = *atEnd.slideMove;
      checkMoveShape(m);
      CHECK(m.level == 9);
      CHECK(m.made);
      CHECK(m.part == 0);
      CHECK(m.runningMs == 0);
      CHECK(m.lostMs == 0);
      CHECK_FALSE(m.leftMs.has_value());
    }
    // (once the search has stopped, no move is told: the depth says where)
    CHECK_FALSE(run.session.progress().slideMove.has_value());
    CHECK(run.session.progress().searchDepth == 9);
  }

  SECTION("asked once the search is past a move's end: the next move's end") {
    SessionRun run(dir, 1);
    std::atomic<bool> asked{false};
    std::atomic<bool> seen{false};
    Asked taken;
    SolveProgress atAsk;
    SolveProgress inNext;
    SolveProgress atEnd;
    // (right after the session was told the end of move 9, which it let
    // pass: nothing was wished for)
    run.afterLevelEnd = [&] {
      if (run.at.load() == 9 && !asked.exchange(true)) {
        atAsk = run.session.progress();
        run.ask(taken, true);
      }
    };
    run.onGrab = [&](std::size_t, std::size_t) {
      if (run.at.load() == 9 && asked.load() && !seen.exchange(true)) {
        inNext = run.session.progress();
      }
    };
    run.onDepth = [&](std::uint64_t depth) {
      if (depth == 10) {
        atEnd = run.session.progress();
      }
    };
    REQUIRE(run.session.start().has_value());
    run.session.wait();
    REQUIRE(run.session.state() == SolveState::Paused);
    CHECK(run.session.progress().pausedAtLevelEnd);
    CHECK(run.puz.getProblem(0).getSearchDepth() == 10);
    checkAsked(taken);
    // as the end of move 9 was told: that move, made
    REQUIRE(atAsk.slideMove.has_value());
    CHECK(atAsk.slideMove->level == 9);
    CHECK(atAsk.slideMove->made);
    // the pause waits in move 10, and is taken at its end
    REQUIRE(seen.load());
    CHECK(inNext.slidePauseAtEnd);
    REQUIRE(inNext.slideMove.has_value());
    CHECK(inNext.slideMove->level == 10);
    CHECK_FALSE(inNext.slideMove->made);
    CHECK(atEnd.slidePauseAtEnd);
    REQUIRE(atEnd.slideMove.has_value());
    CHECK(atEnd.slideMove->level == 10);
    CHECK(atEnd.slideMove->made);
  }
}

// What a pause loses is the move's own work (audit A, finding 3). The time
// the search spends between two moves (it saves itself, writes sets to the
// disk, waits for its offload folder: seconds to hours) is no work of the
// next move: the move's time, and what a pause now would throw away, count
// from where the move began. (They counted from the end of the move before:
// a save alone put a move over the minute below which Pause does not ask.)
// The times kept with the problem count as they did.
TEST_CASE("sliding pause: the time between two moves is not the next move's work",
          "[solve][sliding][session][pause][parallel]") {
  const ScratchDir scratch("slidepauseownwork");
  const std::filesystem::path dir = scratch.path() / "work";
  constexpr std::uint64_t kHeldMs = 400;
  SessionRun run(dir, 1);
  std::atomic<bool> held{false};
  std::atomic<bool> seen{false};
  SolveProgress between;
  SolveProgress inMove;
  // the search held between moves 8 and 9, as a save or an offload wait
  // holds it (a wait in the search's own callback)
  run.afterLevelEnd = [&] {
    if (run.at.load() == 8 && !held.exchange(true)) {
      std::this_thread::sleep_for(std::chrono::milliseconds(kHeldMs));
      between = run.session.progress();
    }
  };
  run.onGrab = [&](std::size_t, std::size_t) {
    if (run.at.load() == 8 && held.load() && !seen.exchange(true)) {
      inMove = run.session.progress();
      run.session.pause();
    }
  };
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  REQUIRE(held.load());
  REQUIRE(seen.load());
  // between the moves: nothing runs, nothing to lose, though the clock of
  // the times kept with the problem has run through the wait
  REQUIRE(between.slideMove.has_value());
  checkMoveShape(*between.slideMove);
  CHECK(between.slideMove->part == 0);
  CHECK(between.slideMove->runningMs == 0);
  CHECK(between.slideMove->lostMs == 0);
  CHECK(between.slideLevelRunningMs >= kHeldMs);
  // in the ninth move: its time is its own, short of the other clock by the
  // wait at least
  REQUIRE(inMove.slideMove.has_value());
  const SlideMove& m = *inMove.slideMove;
  checkMoveShape(m);
  CHECK(m.level == 9);
  CHECK(m.cut);
  CHECK(m.kept.has_value());
  CHECK(m.lostMs <= m.runningMs);
  CHECK(inMove.slideLevelRunningMs >= kHeldMs);
  CHECK(m.runningMs + kHeldMs <= inMove.slideLevelRunningMs);
  // and the log's line of the move cut short tells the same time, not the
  // wait before it
  REQUIRE(run.session.state() == SolveState::Paused);
  const std::vector<std::string> lines = pauseLines(run.takeLog());
  REQUIRE(lines.size() == 1);
  CHECK(lines.front().starts_with("Paused: move 9 cut short after "));
}

// Each end's split of its last level (how its time went to expanding,
// writing, merging) is what the next move's estimate is worked out from
// (audit A, finding 2b). It was thrown away with every run, so the first
// move of each run had none; until the crash recovery copy no longer stops
// sliding solves, that is every move of a deep search. Kept in the session
// for the same search carried on from the depth it stood at; forgotten when
// the solve starts anew.
TEST_CASE("sliding pause: each end's split of its last level outlives the run",
          "[solve][sliding][session][pause][parallel]") {
  const ScratchDir scratch("slidepausesplit");
  const std::filesystem::path dir = scratch.path() / "work";
  SessionRun run(dir, 1);
  // what the level search told of the move (the session's own tell) as
  // each run's first move began, and as its search first told its depth
  std::atomic<SlideMoveTell*> tell{nullptr};
  std::vector<SlideMoveTell::State> atDepth;
  std::vector<SlideMoveTell::State> atFirstGrab;
  std::atomic<bool> grabbed{false};
  std::atomic<bool> first{true};
  run.setUp = [&](SlideSearch& search) {
    tell.store(search.moveTell);
    grabbed.store(false);
    first.store(true);
  };
  run.onDepth = [&](std::uint64_t depth) {
    if (first.exchange(false)) {
      atDepth.push_back(tell.load()->snapshot());
    }
    if (depth == 9) {
      (void)run.session.pauseAtLevelEnd(true);
    }
  };
  run.onGrab = [&](std::size_t, std::size_t) {
    if (!grabbed.exchange(true)) {
      atFirstGrab.push_back(tell.load()->snapshot());
    }
  };
  // the first run: nothing known as it begins; paused at the end of move 9
  // (asked as that move was whole, the search not past its end)
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  REQUIRE(run.session.state() == SolveState::Paused);
  REQUIRE(run.session.progress().pausedAtLevelEnd);
  const std::uint64_t paused = run.puz.getProblem(0).getSearchDepth();
  REQUIRE(paused == 9);
  REQUIRE(atDepth.size() == 1);
  CHECK(atDepth[0].depth == 0);
  CHECK(atDepth[0].split.at(0).passes + atDepth[0].split.at(1).passes == 0);

  // carried on: the same search, from the depth it stood at. Its first move
  // is told with both ends' splits, each of a level of that end
  run.onDepth = [&](std::uint64_t) {
    if (first.exchange(false)) {
      atDepth.push_back(tell.load()->snapshot());
    }
  };
  REQUIRE(run.session.resume().has_value());
  run.session.wait();
  REQUIRE(run.session.state() == SolveState::Finished);
  REQUIRE(atDepth.size() == 2);
  REQUIRE(atFirstGrab.size() == 2);
  CHECK(atDepth[1].searching);
  CHECK(atDepth[1].depth == paused);
  CHECK_FALSE(atDepth[1].made);
  for (const SlideMoveTell::State* told : {&atDepth[1], &atFirstGrab[1]}) {
    for (const SlideLevelSplit& split : told->split) {
      CHECK(split.passes == 1);
      CHECK(split.level > 0);
    }
  }
  CHECK(atFirstGrab[1].stage == SlideMoveStage::Expanding);
  CHECK(atFirstGrab[1].depth == paused);
  CHECK(atFirstGrab[1].began != 0);

  // Solve anew: the search begins at its first move, and what the levels of
  // the solve before took is forgotten
  REQUIRE(run.session.start().has_value());
  run.session.wait();
  REQUIRE(run.session.state() == SolveState::Finished);
  REQUIRE(atDepth.size() == 3);
  CHECK(atDepth[2].depth == 0);
  CHECK(atDepth[2].split.at(0).passes + atDepth[2].split.at(1).passes == 0);
}

// The tell by itself: what is kept through a search's end and for which
// search, the move named between two moves, and the writing told apart.
TEST_CASE("sliding pause: the move tell across the runs of a search", "[solve][sliding][pause]") {
  SlideMoveTell tell;
  // a search named 77, five moves deep, makes a level of its start end
  tell.searching(true, 5, 77);
  SlideMoveTell::State st = tell.snapshot();
  CHECK(st.searching);
  CHECK(st.depth == 5);
  CHECK_FALSE(st.made);
  CHECK(st.began == 0);
  tell.begin(0, 1000, false);
  tell.joined();
  tell.joined();
  tell.count(1000);
  tell.writing(true);
  tell.tookLast();
  tell.expanded();
  tell.writing(false);
  st = tell.snapshot();
  CHECK(st.stage == SlideMoveStage::Expanding);
  CHECK(st.depth == 5);
  CHECK(st.began != 0);
  CHECK(st.expandedAt != 0);
  CHECK(st.done == 1000);
  CHECK_FALSE(st.cut);
  tell.merging();
  tell.passDone();
  CHECK(tell.snapshot().stage == SlideMoveStage::Merging);
  // whole: a move deeper, that move made until the search is past its end
  tell.whole();
  st = tell.snapshot();
  CHECK(st.stage == SlideMoveStage::None);
  CHECK(st.depth == 6);
  CHECK(st.made);
  CHECK(st.split.at(0).passes == 1);
  CHECK(st.split.at(0).level == 1000);
  CHECK(st.split.at(1).passes == 0);
  tell.pastEnd();
  st = tell.snapshot();
  CHECK(st.depth == 6);
  CHECK_FALSE(st.made);
  // a move cut short: none under way, not made, the depth as it was
  tell.begin(1, 2000, true);
  CHECK(tell.snapshot().cut);
  tell.none();
  st = tell.snapshot();
  CHECK(st.stage == SlideMoveStage::None);
  CHECK(st.depth == 6);
  CHECK_FALSE(st.made);
  CHECK_FALSE(st.cut);

  // the search ends: no move is told, the split and the depth are kept, and
  // when the last move began (for the log's line of a move cut short)
  const std::int64_t began = st.began;
  tell.searching(false);
  st = tell.snapshot();
  CHECK_FALSE(st.searching);
  CHECK(st.began == began);
  CHECK(st.split.at(0).passes == 1);
  // carried on by the same search from that depth: the split is there
  tell.searching(true, 6, 77);
  st = tell.snapshot();
  CHECK(st.split.at(0).passes == 1);
  CHECK(st.split.at(0).level == 1000);
  CHECK(st.began == 0);
  CHECK(st.passesDone == 0);
  // (and through the session's own word before each search)
  tell.searching(false);
  tell.searching(false);
  tell.searching(true, 6, 77);
  CHECK(tell.snapshot().split.at(0).passes == 1);
  // the same search from another depth (left as it was last saved while it
  // ran), and another search at the same depth: none
  tell.searching(false);
  tell.searching(true, 4, 77);
  CHECK(tell.snapshot().split.at(0).passes == 0);
  tell.begin(0, 500, false);
  tell.merging();
  tell.passDone();
  tell.whole();
  tell.searching(false);
  tell.searching(true, 5, 78);
  CHECK(tell.snapshot().split.at(0).passes == 0);
  // forgotten when the solve starts anew
  tell.begin(0, 500, false);
  tell.merging();
  tell.passDone();
  tell.whole();
  tell.searching(false);
  tell.forget();
  tell.searching(true, 6, 78);
  CHECK(tell.snapshot().split.at(0).passes == 0);
}

// What the tell says a pause keeps of the move (D.8): where the level search
// can keep it, in the expansion, the visited wait and an earlier pass's
// merges, never past a move to the goal; of an end's first level after a
// carry, its first pass alone; and what that work takes.
// The tests' pause that keeps nothing (SlideSettings::keepNothing, which the
// engine sets for the app's e2e tests of the Pause question): in a later
// part of a move made in parts, at its first grab, neither the passes done
// nor the blocks of the one it halts are kept, the move is told as lost
// whole, and the search is saved at the move before, no partial.bin beside
// it, as a search with no work folder for them would be.
TEST_CASE("sliding pause: a pause that keeps nothing cuts the move whole",
          "[solve][sliding][pause][keepwork][parallel][slow]") {
  const ScratchDir scratch("slidepausekeepnothing");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::uint64_t depth = 10;
  REQUIRE(reference().expands(depth) > 4000);
  GrabPause run;
  pauseAtGrab(dir, depth, 3, 1, Grab::First, run, false, true);
  REQUIRE(run.asked);
  CHECK(run.waited);
  REQUIRE(run.passes == 3);
  CHECK(run.told.cut);
  CHECK_FALSE(run.told.keeps);
  checkTold(run.told, run.search, depth, 2, 3);
  CHECK_FALSE(run.search.blocksKept.has_value());
  CHECK(run.search.partsKept == 0);
  CHECK_FALSE(savedView(dir).sidecar);
  checkPaused(run.search, run.levels.lines, run.progress.load(), dir, depth, 3,
              VisitedLeft::Whole);
  checkCarriedOn(dir, run.levels.lines, run.progress.load());
}

TEST_CASE("sliding pause: the move tell says what a pause keeps", "[solve][sliding][pause][keepwork]") {
  SlideMoveTell tell;
  tell.searching(true, 5, 77);
  // a level the search cannot keep (no work folder): nothing
  tell.begin(0, 1000, true);
  tell.keeping(false, true);
  SlideMoveTell::State st = tell.snapshot();
  CHECK(st.cut);
  CHECK_FALSE(st.keeps);
  // one it can: in the expansion, with the runs written and the keys held
  tell.begin(0, 1000, true);
  tell.keeping(true, true);
  CHECK_FALSE(tell.snapshot().carried);
  tell.joined();
  tell.ran(300);
  tell.heldCount()->fetch_add(700);
  st = tell.snapshot();
  CHECK(st.keeps);
  CHECK(st.keptBytes == 300);
  CHECK(st.heldBytes == 700);
  tell.heldCount()->fetch_sub(700);
  // the visited wait keeps the expansion
  tell.tookLast();
  tell.expanded();
  CHECK(tell.snapshot().stage == SlideMoveStage::Visited);
  CHECK(tell.snapshot().keeps);
  // the move whole once the merge beside it is: nothing cut, nothing kept
  tell.visitedMerged();
  CHECK_FALSE(tell.snapshot().cut);
  CHECK_FALSE(tell.snapshot().keeps);
  // a move made in three passes: the passes done counted, in the merges of
  // an earlier pass as in its expansion; a move to the goal keeps nothing
  tell.begin(1, 1000, false);
  tell.keeping(true, true);
  tell.pass(2, 3, 5000);
  tell.ran(100);
  st = tell.snapshot();
  CHECK(st.keeps);
  CHECK(st.keptBytes == 5100);
  tell.merging();
  CHECK(tell.snapshot().cut);
  CHECK(tell.snapshot().keeps);
  tell.pass(3, 3, 9000);
  CHECK(tell.snapshot().keptBytes == 9000);
  tell.hitGoal();
  CHECK(tell.snapshot().cut);
  CHECK_FALSE(tell.snapshot().keeps);
  // an end's first level after a carry: its first pass alone
  tell.begin(0, 1000, false);
  tell.keeping(true, false);
  tell.pass(1, 2, 0);
  CHECK(tell.snapshot().keeps);
  tell.merging();
  CHECK_FALSE(tell.snapshot().keeps);
  tell.pass(2, 2, 400);
  CHECK_FALSE(tell.snapshot().keeps);
  // a move carried on from what a pause kept: told so, its runs taken up
  tell.begin(0, 1000, false);
  tell.keeping(true, true);
  tell.pass(1, 1, 0);
  tell.tookUp(600, 2000);
  st = tell.snapshot();
  CHECK(st.carried);
  CHECK(st.keeps);
  CHECK(st.keptBytes == 2000);
  CHECK(st.done == 600);
  // (passes taken up alone, no blocks)
  tell.begin(0, 1000, false);
  tell.carriedOn();
  CHECK(tell.snapshot().carried);
  tell.searching(false);
}
