// SPDX-License-Identifier: GPL-3.0-or-later
// A search stopped inside a move's expansion and carried on comes to what
// the same search never stopped comes to
// (docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md, group D, D.1): the
// tests' stop after so many grabs of a pass's blocks
// (SlideSearch::stopAtGrab) and the harness that compares
// (keepwork_harness.h), on searches of every key width, from both ends and
// from the start alone, with a window of levels, an offload folder, levels
// made in parts and a search carried on as the relaxed puzzle's.
//
// A pause that halts a pass keeps what the blocks it expanded reached
// (D.2): the runs written out, the arrangement the pass would have gone on
// from, and the count; every stop of every case here is checked for it by
// the harness and by the level search itself (SlideSearch::proveBlocksKept),
// and the cases below the D.1 ones stop only, at many more grabs and with
// one to four threads, and try what keeps nothing (an abort, nowhere to
// save, a run that cannot be written) and the threads' builders
// (RunBuilder::keep).
//
// The stop's save leaves those runs in the search's folder, named by the
// sidecar beside the state (D.3: partial.bin, with the passes done of a
// level made in parts): the harness checks the sidecar of every stop
// against what the pause handed over, and the cases at the end of this file
// are the sidecar's own (its bytes, what a reader refuses, what a search
// carried on makes of one it cannot take up, the folder a run killed during
// the save leaves, an older build, a switch). Until a search takes the runs
// up (D.4), the run that carries the search on reads and checks the
// sidecar, lets go of the runs and makes the move again: the D.1 cases are
// the baseline D.4 to D.6 must keep, and D.4 adds that the work kept was
// used (KeepWorkResult::blocksTakenUp).
#include "keepwork_harness.h"
#include "sliding_test_helpers.h"

#include "../scratch_dir.h"

#include "shapelogic/base/stop.h"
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
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::sliding;
using namespace sl::test;

namespace {

// A search with nested slides on `grid`, from both ends, two threads, in
// the work folder.
SlideSearch nestedIn(const std::filesystem::path& work, int grid) {
  SlideSearch s = nestedSearch(grid);
  s.threads = 2;
  s.workDir = work.string();
  return s;
}

// The kinds of search the cases stop: `heart` is settledHeartBoard(1)
// (levels of up to 229 blocks, 29 grabs, from both ends), `small`
// settledHeartBoard(284) (up to 4 grabs from both ends, 97 from the start
// alone), `wide` wideHeartBoard(true, 3) (the relaxed puzzle's).
TakeUpKind bothEnds(const GridBoard& g) {
  return {"both ends with nested slides", &g,
          [](const std::filesystem::path& w) { return nestedIn(w, 0); }};
}

TakeUpKind everyLevelAFile(const GridBoard& g) {
  return {"both ends, every set a file, saved as it runs", &g,
          [](const std::filesystem::path& w) {
            SlideSearch s = nestedIn(w, 0);
            s.memoryLevelBytes = 1;
            s.autosaveFloorSeconds = 0;
            s.autosaveEveryLevel = true;
            return s;
          }};
}

TakeUpKind keyed(const GridBoard& g, unsigned int bits, SlidePacking packing) {
  return {"both ends in keys of " + std::to_string(bits) + " bits or wider", &g,
          [bits, packing](const std::filesystem::path& w) {
            SlideSearch s = nestedIn(w, 0);
            s.minKeyBits = bits;
            s.packing = packing;
            return s;
          }};
}

TakeUpKind oneEnd(const GridBoard& g, int grid) {
  return {"from the start alone on a grid of " + std::to_string(grid), &g,
          [grid](const std::filesystem::path& w) {
            SlideSearch s = nestedIn(w, grid);
            s.oneEnd = true;
            return s;
          }};
}

TakeUpKind windowed(const GridBoard& g) {
  return {"a window of 3 levels from the first move", &g, [](const std::filesystem::path& w) {
            SlideSearch s = nestedIn(w, 0);
            s.window = 3;
            return s;
          }};
}

TakeUpKind offloaded(const GridBoard& g) {
  return {"every set a file, the old levels in an offload folder", &g,
          [](const std::filesystem::path& w) {
            SlideSearch s = nestedIn(w, 0);
            s.memoryLevelBytes = 1;
            s.autosaveFloorSeconds = 0;
            s.autosaveEveryLevel = true;
            const std::filesystem::path off = w.parent_path() / "off";
            std::filesystem::create_directories(off);
            s.offload.dir = off.string();
            s.offload.sameDiskOk = true;
            s.offload.pace = OffloadPace::EachLevel;
            return s;
          }};
}

TakeUpKind inParts(const GridBoard& g, unsigned int parts) {
  return {"every level in " + std::to_string(parts) + " parts", &g,
          [parts](const std::filesystem::path& w) {
            SlideSearch s = nestedIn(w, 0);
            s.parts = parts;
            return s;
          }};
}

// Efficiency mode's search of the relaxed puzzle on a grid of 6, with a
// window of levels, carried on from the board's own search saved `depth`
// moves deep (made first in the work folder, and kept: keepSaved).
TakeUpKind relaxedCarry(const GridBoard& g, unsigned int depth) {
  return {"the relaxed puzzle's, carried on from " + std::to_string(depth) + " moves", &g,
          [](const std::filesystem::path& w) {
            SlidingOptions o;
            o.nested = true;
            o.grid = 6;
            o.efficiency = true;
            o.windowFromSaved = true;
            o.workDir = w.string();
            SlideSearch s = slideSearchFor(o, 6);
            s.threads = 2;
            s.keepSaved = true;
            return s;
          },
          [&g, depth](const std::filesystem::path& w) {
            SlideSearch full = nestedIn(w, 6);
            full.maxDepth = depth;
            REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
            REQUIRE(full.saved);
          }};
}

// Every stop of `points` against the search never stopped, the threads of
// the runs stopped going 1, 2, 3 in turn, and only every `toEnd`th stop
// (and those of the last move) carried on to the search's end.
unsigned int sweep(KeepWorkHarness& h, const std::vector<SlideGrabStop>& points,
                   unsigned int toEnd = 1) {
  unsigned int setForSet = 0;
  for (std::size_t k = 0; k < points.size(); k++) {
    KeepWorkRun run;
    run.stopThreads = static_cast<unsigned int>(1 + k % 3);
    run.carryThreads = 2;
    run.toEnd = k % toEnd == 0;
    const KeepWorkResult r = h.stopAndCarryOn(points[k], run);
    CHECK(r.stopped);
    setForSet += r.setForSet ? 1 : 0;
  }
  return setForSet;
}

// What the pauses of one pass of a move kept, stop for stop (stopOnly: the
// harness has checked each by itself), against each other. The blocks a
// stop names hold other arrangements with another thread count (a level
// made in memory is cut where the threads of its merge met), so the stops
// are put in the order of the arrangements they expanded, which is the
// order of the arrangements they would go on from: a stop that expanded
// more of the level kept everything the other kept, of each kind, and two
// that expanded as many kept the same.
struct KeptOfPass {
  std::vector<KeepWorkResult> stops;

  void add(KeepWorkResult r) {
    REQUIRE(r.stopped);
    REQUIRE(r.blocksKept.has_value());
    stops.push_back(std::move(r));
  }

  // The stops compared; gives how many pairs of them expanded as many.
  unsigned int compare() {
    std::ranges::stable_sort(stops, {}, [](const KeepWorkResult& r) { return r.blocksKept->keys; });
    unsigned int same = 0;
    for (std::size_t k = 1; k < stops.size(); k++) {
      const KeepWorkResult& less = stops[k - 1];
      const KeepWorkResult& more = stops[k];
      INFO("the stops after " << less.at.grabs << " and " << more.at.grabs << " grabs, having "
                              << "expanded " << less.blocksKept->keys << " and "
                              << more.blocksKept->keys << " arrangements");
      CHECK(std::ranges::includes(more.keptRuns, less.keptRuns));
      CHECK(std::ranges::includes(more.keptOneWay, less.keptOneWay));
      if (less.blocksKept->keys == more.blocksKept->keys) {
        same++;
        CHECK(less.blocksKept->next == more.blocksKept->next);
        CHECK((less.keptRuns == more.keptRuns));
        CHECK((less.keptOneWay == more.keptOneWay));
      } else {
        CHECK(less.blocksKept->next != more.blocksKept->next);
      }
    }
    return same;
  }
};

// Stops only, after each of `grabs` grabs of the pass `pass` of the move
// from `move` moves deep, the threads of the runs going through `threads`
// in turn: each checked by the harness, and all against each other.
void stopsOnly(KeepWorkHarness& h, std::uint64_t move, unsigned int pass,
               const std::vector<std::size_t>& grabs, const std::vector<unsigned int>& threads) {
  const KeepWorkMove& m = h.moves().at(move);
  KeptOfPass kept;
  std::size_t turn = 0;
  for (const std::size_t g : grabs) {
    REQUIRE(g < m.grabs);
    KeepWorkRun run;
    run.stopThreads = threads[turn++ % threads.size()];
    kept.add(h.stopOnly({.on = true, .move = move, .end = m.end, .pass = pass, .grabs = g}, run));
  }
  kept.compare();
}

// Every `step`th grab of a pass of `grabs`, from its first, and its last.
std::vector<std::size_t> everyGrab(std::size_t grabs, std::size_t step = 1) {
  std::vector<std::size_t> out;
  for (std::size_t g = 0; g < grabs; g += step) {
    out.push_back(g);
  }
  if (out.back() != grabs - 1) {
    out.push_back(grabs - 1);
  }
  return out;
}

// The files of a folder and of the folders in it, their names in a line.
std::string filesIn(const std::filesystem::path& dir) {
  std::set<std::string> names;
  if (std::filesystem::exists(dir)) {
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
      if (e.is_regular_file()) {
        names.insert(e.path().filename().string());
      }
    }
  }
  std::string line;
  for (const std::string& name : names) {
    line += (line.empty() ? "" : " ") + name;
  }
  return line;
}

// Keys for a builder's pieces: `count` of them, in no order, of `distinct`
// values (no multiple of 7919), each of them among any `distinct` in a row,
// so some come up again where count is the larger.
std::vector<std::uint64_t> scattered(std::uint64_t count, std::uint64_t distinct) {
  std::vector<std::uint64_t> keys;
  keys.reserve(count);
  for (std::uint64_t i = 0; i < count; i++) {
    // (a prime that does not divide the number of values: a permutation)
    keys.push_back(i * 7919 % distinct * 3 + 1);
  }
  return keys;
}

}  // namespace

// A stop inside a move's expansion, after so many grabs of its blocks, as a
// pause there stops it: the search saved at the move before, and carried
// on it makes the move again, to the levels (as arrangements), visited
// sets, count and path of the search never stopped. On the small board
// from both ends: before a move's first grab and its last, and inside the
// move that ends the search (the ends meet). (Every run saves, and syncs
// what it writes: the quick cases keep to a few stops.)
TEST_CASE("sliding: a search stopped inside a move's expansion comes to the levels of one never "
          "stopped",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  REQUIRE(h.lastMove() == 17);
  REQUIRE(h.moves().at(16).grabs == 4);
  REQUIRE(h.moves().at(17).grabs == 4);
  const std::vector<SlideGrabStop> points = {
      {.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 0},
      {.on = true, .move = 16, .end = -1, .pass = 0, .grabs = 3},
      {.on = true, .move = 17, .end = 0, .pass = 0, .grabs = 2},
  };
  sweep(h, points, 2);
}

// The stop takes exactly the grabs it names with any number of threads
// (the harness counts the grabs expanded, SlideSearch::onGrab), and the
// search carried on with another comes to the same; a stop that names no
// grab of the move (one past its last, a pass it does not have, the other
// end) does not stop the search.
TEST_CASE("sliding: the stop inside a move takes the grabs it names whatever the threads",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  const SlideGrabStop at{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 2};
  for (const unsigned int threads : {1U, 2U, 4U}) {
    INFO(threads << " threads");
    KeepWorkRun run;
    run.stopThreads = threads;
    run.carryThreads = 5 - threads;
    run.toEnd = threads == 1;
    const KeepWorkResult r = h.stopAndCarryOn(at, run);
    CHECK(r.stopped);
    CHECK(r.blocksTaken == 2 * sliding::detail::kBlocksPerGrab);
    // (until group D keeps the move's work, a stop cuts the move short and
    // Continue makes it again from its first block; D.4 checks here that
    // the blocks kept were taken up: r.blocksTakenUp == r.blocksTaken)
    CHECK(r.levelCut);
    CHECK(r.partsKept == 0);
  }
  for (const SlideGrabStop& none : {
           SlideGrabStop{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 4},
           SlideGrabStop{.on = true, .move = 16, .end = 1, .pass = 1, .grabs = 0},
           SlideGrabStop{.on = true, .move = 16, .end = 0, .pass = 0, .grabs = 1},
       }) {
    INFO("pass " << none.pass << ", end " << none.end << ", " << none.grabs << " grabs");
    CHECK_FALSE(h.stopAndCarryOn(none).stopped);
  }
}

// A stop in a later pass of a move made in parts is a pause there: the
// passes done are kept beside the state (group C) and taken up, the rest of
// the move made from the pass stopped, to the levels of the search never
// stopped (whose levels are made in the same parts).
TEST_CASE("sliding: a stop inside a later pass of a move made in parts keeps the passes done",
          "[sliding][parts][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(inParts(small, 3));
  REQUIRE(h.moves().at(16).passes == 3);
  for (const SlideGrabStop& at : {
           SlideGrabStop{.on = true, .move = 16, .end = -1, .pass = 1, .grabs = 1},
           SlideGrabStop{.on = true, .move = 16, .end = -1, .pass = 2, .grabs = 3},
       }) {
    KeepWorkRun run;
    run.toEnd = at.pass == 1;
    const KeepWorkResult r = h.stopAndCarryOn(at, run);
    CHECK(r.stopped);
    CHECK(r.partsKept == at.pass);
    CHECK(r.partsTakenUp == at.pass);
  }
}

// The board with levels of up to 29 grabs in keys of every width: after
// one grab and all but the last of the move before the last, and half way
// through the last.
TEST_CASE("sliding: a search stopped inside a move's expansion comes to the levels of one never "
          "stopped, in keys of every width",
          "[sliding][resume][keepwork][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  const std::array<std::pair<unsigned int, SlidePacking>, 5> keys = {{
      {0, SlidePacking::Auto},
      {128, SlidePacking::Always},
      {192, SlidePacking::Never},
      {256, SlidePacking::Auto},
      {512, SlidePacking::Never},
  }};
  std::set<unsigned int> widths;
  for (const auto& [bits, packing] : keys) {
    KeepWorkHarness h(keyed(heart, bits, packing));
    widths.insert(h.keyWidth());
    REQUIRE(h.lastMove() == 13);
    REQUIRE(h.moves().at(12).grabs == 19);
    sweep(h, {{.on = true, .move = 12, .end = -1, .pass = 0, .grabs = 1},
              {.on = true, .move = 12, .end = -1, .pass = 0, .grabs = 18},
              {.on = true, .move = 13, .end = -1, .pass = 0, .grabs = 14}},
          2);
  }
  CHECK(widths == std::set<unsigned int>{64, 128, 192, 256, 512});
}

// The sweeps (each of a search's last moves, after no grab, one, half and
// all but the last of each pass) of the searches that keep their sets out
// of memory, every set a file and the search saved as it runs (on the
// small board too), and their old levels in an offload folder.
TEST_CASE("sliding: a search stopped inside a move's expansion comes to the levels of one never "
          "stopped, its sets on the disk or offloaded",
          "[sliding][resume][keepwork][offload][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  for (const TakeUpKind& kind : {everyLevelAFile(heart), offloaded(heart)}) {
    KeepWorkHarness h(kind);
    sweep(h, h.points(12, h.lastMove(), false), 3);
  }
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(everyLevelAFile(small));
  sweep(h, h.points(16, h.lastMove(), false), 2);
}

// The same of a search whose levels are made in three parts, in every
// pass: a stop in a later one keeps the passes done (group C).
TEST_CASE("sliding: a search stopped inside a move's expansion comes to the levels of one never "
          "stopped, its levels made in parts",
          "[sliding][resume][keepwork][parts][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  KeepWorkHarness h(inParts(heart, 3));
  for (const SlideGrabStop& at : h.points(13, h.lastMove(), true)) {
    const KeepWorkResult r = h.stopAndCarryOn(at);
    CHECK(r.stopped);
    CHECK(r.partsKept == at.pass);
    CHECK(r.partsTakenUp == at.pass);
  }
}

// The same from the start alone (its levels compared at every depth, its
// count only before the last: a search from the start alone counts its last
// level as far as its threads got), with nested slides and with loose stops.
// Its last move is stopped before its first grab only: it reaches the goal
// in a block no later stop need come to.
TEST_CASE("sliding: a search stopped inside a move's expansion comes to the levels of one never "
          "stopped, from the start alone",
          "[sliding][resume][keepwork][cells][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  const GridBoard small = settledHeartBoard(284);
  for (const auto& [kind, from] : {std::make_pair(oneEnd(small, 0), 15U),
                                   std::make_pair(oneEnd(heart, 3), 10U)}) {
    KeepWorkHarness h(kind);
    CHECK_FALSE(h.fromGoal());
    std::vector<SlideGrabStop> points = h.points(from, h.lastMove() - 1, false);
    points.push_back({.on = true, .move = h.lastMove(), .end = 0, .pass = 0, .grabs = 0});
    sweep(h, points, 4);
  }
}

// The same with a window of levels from the first move (the ends met, the
// path made of two halves); and carried on as the relaxed puzzle's with a
// window of levels, from the board's own search (its first move after the
// carry, whose level is looked up in the wall, among them).
TEST_CASE("sliding: a search stopped inside a move's expansion comes to the levels of one never "
          "stopped, with a window and as the relaxed puzzle's",
          "[sliding][resume][keepwork][window][relaxed][carry][cells][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  const GridBoard wide = wideHeartBoard(true, 3);
  {
    KeepWorkHarness h(windowed(heart));
    sweep(h, h.points(12, h.lastMove(), false), 3);
  }
  {
    KeepWorkHarness h(relaxedCarry(wide, 10));
    REQUIRE(h.moves().begin()->first == 10);
    std::vector<SlideGrabStop> points = h.points(15, h.lastMove(), false);
    points.push_back({.on = true, .move = 10, .end = -1, .pass = 0, .grabs = 0});
    sweep(h, points, 3);
  }
}

// What a pause inside a move's expansion keeps of it (D.2) is what the
// blocks before the stop reach, whatever the threads: a move of the small
// board stopped after two of its four grabs with one to four threads,
// before its first and after all but its last, each stop checked by the
// harness (the count against the level's file, the runs by the level
// search's own check against a pass never stopped) and all against each
// other. A stop before the first grab keeps no run. (Every grab with every
// thread count: the slow case below.)
TEST_CASE("sliding: a pause inside a move's expansion keeps what the blocks before it reach, "
          "whatever the threads",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  const KeepWorkMove& move = h.moves().at(16);
  REQUIRE(move.grabs == 4);
  KeptOfPass kept;
  for (const auto& [grabs, threads] : std::vector<std::pair<std::size_t, unsigned int>>{
           {2, 1}, {2, 2}, {2, 3}, {2, 4}, {0, 3}, {3, 4}}) {
    KeepWorkRun run;
    run.stopThreads = threads;
    KeepWorkResult r =
        h.stopOnly({.on = true, .move = 16, .end = move.end, .pass = 0, .grabs = grabs}, run);
    REQUIRE(r.blocksKept.has_value());
    CHECK((r.blocksKept->runs + r.blocksKept->oneWayRuns == 0) == (grabs == 0));
    CHECK((r.blocksKept->flushBytes == 0) == (grabs == 0));
    kept.add(std::move(r));
  }
  kept.compare();
}

// What keeps nothing: an abort (the search is thrown away), a pause of a
// search with nowhere to save, and a pause whose last runs cannot be
// written (the disk fills as the pause writes them), which is saved all the
// same, as a stop that kept nothing saves it, and carried on comes to the
// search never stopped.
TEST_CASE("sliding: an abort inside a move's expansion keeps nothing, nor a pause that cannot "
          "write what it would keep",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);

  SECTION("an abort") {
    const ScratchDir scratch("slidekeepabort");
    const std::filesystem::path dir = scratch.path() / "work";
    const StopSource stop;
    SlideSearch s = nestedIn(dir, 0);
    s.stop = stop.token();
    s.proveBlocksKept = true;
    SlideStopProgress stopping;
    s.stopProgress = &stopping;
    std::atomic<std::uint64_t> moveAt{0};
    std::atomic<bool> asked{false};
    s.onDepth = [&](std::uint64_t depth) { moveAt.store(depth); };
    s.onGrab = [&](std::size_t, std::size_t) {
      if (moveAt.load() == 16 && !asked.exchange(true)) {
        stop.request(StopKind::Abort);
      }
    };
    CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
    REQUIRE(asked.load());
    CHECK(s.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(s.saved);
    CHECK_FALSE(s.blocksKept.has_value());
    CHECK_FALSE(s.blocksProof.has_value());
    // (no run was written for it)
    CHECK(stopping.flushTotalBytes.load() == 0);
    CHECK_THAT(filesIn(dir), Catch::Matchers::IsEmpty());
  }

  SECTION("a pause with nowhere to save") {
    SlideSearch s = nestedSearch(0);
    s.threads = 2;
    s.proveBlocksKept = true;
    s.stopAtGrab = {.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 2};
    SlideStopProgress stopping;
    s.stopProgress = &stopping;
    CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
    REQUIRE(s.grabStopped.has_value());
    CHECK(s.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(s.saved);
    CHECK_FALSE(s.blocksKept.has_value());
    CHECK_FALSE(s.blocksProof.has_value());
    CHECK(stopping.flushTotalBytes.load() == 0);
  }

  SECTION("a pause whose last runs cannot be written") {
    KeepWorkHarness h(bothEnds(small));
    for (const unsigned int threads : {1U, 3U}) {
      INFO(threads << " threads");
      std::mutex logMutex;
      std::vector<std::string> log;
      KeepWorkRun run;
      run.stopThreads = threads;
      run.keeps = false;
      // (the search keeps its sets in memory: the first file it writes is
      // the first run of the pause's, which fails; the save's are written)
      run.arm = [&](SlideSearch& s) {
        s.failWriteAt = 1;
        s.failWriteOnce = true;
        s.onLog = [&](LogLevel, const std::string& line) {
          const std::lock_guard<std::mutex> lock(logMutex);
          log.push_back(line);
        };
      };
      const KeepWorkResult r =
          h.stopAndCarryOn({.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 2}, run);
      CHECK(r.stopped);
      CHECK(r.levelCut);
      const std::lock_guard<std::mutex> lock(logMutex);
      CHECK(std::ranges::count_if(log, [](const std::string& line) {
              return line.find("could not be written") != std::string::npos;
            }) == 1);
    }
  }
}

// The threads' builders for a pause's flush (RunBuilder::keep): the pieces
// held become one run, a file at once, of every key once, and the bytes of
// keys held are told as written, all of them once the run is whole; an
// abort ends it with no run, no file and nothing marked failed; a run that
// cannot be written ends it as a failed write, which the store takes back
// (SetStore::forgive).
TEST_CASE("sliding: a builder's last pieces are kept as a run for a pause's flush",
          "[sliding][keepwork]") {
  using sliding::detail::RunBuilder;
  using sliding::detail::SearchFolder;
  using sliding::detail::SetStore;
  const ScratchDir scratch("slidekeeprun");
  SearchFolder folder((scratch.path() / "work").string(), 77);
  // (memory for everything: a run goes to a file only where it is asked to)
  SetStore<std::uint64_t> store(folder, std::uint64_t{1} << 30, 0, nullptr, levels::FileOptions{});
  const std::uint64_t cap = std::uint64_t{1} << 30;
  const std::size_t piece = sliding::detail::kPiece;

  SECTION("whole: three pieces and the keys not sorted yet") {
    const std::vector<std::uint64_t> keys = scattered(3 * piece + 1000, 2 * piece);
    RunBuilder<std::uint64_t> b(store, cap);
    for (const std::uint64_t k : keys) {
      REQUIRE(b.emit(k));
    }
    const std::uint64_t held = b.held();
    CHECK(held >= 1000 * sizeof(std::uint64_t));
    CHECK(held <= keys.size() * sizeof(std::uint64_t));
    CHECK(b.runs.empty());
    // (a pause does not end it: it is what asked for it)
    const StopSource stop;
    stop.request(StopKind::Pause);
    std::atomic<std::uint64_t> written{0};
    REQUIRE(b.keep(stop.token(), &written) == RunBuilder<std::uint64_t>::Kept::Whole);
    CHECK(written.load() == held);
    CHECK(b.held() == 0);
    CHECK(store.pieces.load() == 0);
    REQUIRE(b.runs.size() == 1);
    CHECK_FALSE(b.runs[0]->inMemory());
    CHECK(b.runs[0]->path().parent_path() == folder.dir);
    CHECK(std::filesystem::exists(b.runs[0]->path()));
    std::vector<std::uint64_t> expected = keys;
    std::ranges::sort(expected);
    expected.erase(std::unique(expected.begin(), expected.end()), expected.end());
    std::vector<std::uint64_t> got;
    REQUIRE(b.runs[0]->load(got));
    CHECK((got == expected));
    // with nothing held there is nothing to keep, and no run is made
    REQUIRE(b.keep(stop.token(), &written) == RunBuilder<std::uint64_t>::Kept::Whole);
    CHECK(written.load() == held);
    CHECK(b.runs.size() == 1);
  }

  SECTION("whole: a single piece, and no one told") {
    RunBuilder<std::uint64_t> b(store, cap);
    for (const std::uint64_t k : scattered(500, 400)) {
      REQUIRE(b.emit(k));
    }
    const StopSource stop;
    REQUIRE(b.keep(stop.token(), nullptr) == RunBuilder<std::uint64_t>::Kept::Whole);
    REQUIRE(b.runs.size() == 1);
    CHECK_FALSE(b.runs[0]->inMemory());
    CHECK(b.runs[0]->size() == 400);
  }

  SECTION("an abort ends it") {
    RunBuilder<std::uint64_t> b(store, cap);
    for (const std::uint64_t k : scattered(3 * piece + 1000, 8 * piece)) {
      REQUIRE(b.emit(k));
    }
    const std::uint64_t held = b.held();
    const StopSource stop;
    stop.request(StopKind::Abort);
    std::atomic<std::uint64_t> written{0};
    REQUIRE(b.keep(stop.token(), &written) == RunBuilder<std::uint64_t>::Kept::Aborted);
    // (it looked at the stop after the first keys it told)
    CHECK(written.load() > 0);
    CHECK(written.load() < held);
    CHECK(b.runs.empty());
    CHECK(b.held() == 0);
    CHECK(store.pieces.load() == 0);
    CHECK(store.failure == SlideOutcome::NoPath);
    CHECK(store.error.empty());
    CHECK_THAT(filesIn(scratch.path()), Catch::Matchers::IsEmpty());
  }

  SECTION("a run that cannot be written") {
    store.failWritesAt(1, false);
    RunBuilder<std::uint64_t> b(store, cap);
    for (const std::uint64_t k : scattered(piece + 1000, 8 * piece)) {
      REQUIRE(b.emit(k));
    }
    const StopSource stop;
    std::atomic<std::uint64_t> written{0};
    REQUIRE(b.keep(stop.token(), &written) == RunBuilder<std::uint64_t>::Kept::Failed);
    CHECK(b.runs.empty());
    CHECK(b.held() == 0);
    CHECK(store.pieces.load() == 0);
    CHECK(store.failure == SlideOutcome::Disk);
    CHECK_FALSE(store.error.empty());
    CHECK_THAT(filesIn(scratch.path()), Catch::Matchers::IsEmpty());
    // taken back: the store is as before the write
    store.forgive();
    CHECK(store.failure == SlideOutcome::NoPath);
    CHECK(store.error.empty());
  }
}

// The same at every grab: of the small board's last two moves with each
// thread count (the four stops before a move's first grab, at the least,
// expanded as many: nothing); and on the board with levels of up to 29
// grabs, of the move before the last, and at every third of the last, with
// one to four threads in turn.
TEST_CASE("sliding: a pause inside a move's expansion keeps what the blocks before it reach, at "
          "every grab",
          "[sliding][resume][keepwork][parallel][slow]") {
  {
    const GridBoard small = settledHeartBoard(284);
    KeepWorkHarness h(bothEnds(small));
    REQUIRE(h.lastMove() == 17);
    for (const std::uint64_t at : {16U, 17U}) {
      const KeepWorkMove& move = h.moves().at(at);
      KeptOfPass kept;
      for (std::size_t grabs = 0; grabs < move.grabs; grabs++) {
        for (const unsigned int threads : {1U, 2U, 3U, 4U}) {
          KeepWorkRun run;
          run.stopThreads = threads;
          kept.add(h.stopOnly(
              {.on = true, .move = at, .end = move.end, .pass = 0, .grabs = grabs}, run));
        }
      }
      CHECK(kept.compare() >= 3);
    }
  }
  const GridBoard heart = settledHeartBoard(1);
  KeepWorkHarness h(bothEnds(heart));
  REQUIRE(h.lastMove() == 13);
  stopsOnly(h, 12, 0, everyGrab(h.moves().at(12).grabs), {1, 2, 3, 4});
  stopsOnly(h, 13, 0, everyGrab(h.moves().at(13).grabs, 3), {4, 3, 2, 1});
}

// In keys of every width, every sixth grab of the move before the last,
// with four threads, three, two and one in turn.
TEST_CASE("sliding: a pause inside a move's expansion keeps what the blocks before it reach, in "
          "keys of every width",
          "[sliding][resume][keepwork][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  const std::array<std::pair<unsigned int, SlidePacking>, 5> keys = {{
      {0, SlidePacking::Auto},
      {128, SlidePacking::Always},
      {192, SlidePacking::Never},
      {256, SlidePacking::Auto},
      {512, SlidePacking::Never},
  }};
  std::set<unsigned int> widths;
  for (const auto& [bits, packing] : keys) {
    KeepWorkHarness h(keyed(heart, bits, packing));
    widths.insert(h.keyWidth());
    stopsOnly(h, 12, 0, everyGrab(h.moves().at(12).grabs, 6), {4, 3, 2, 1});
  }
  CHECK(widths == std::set<unsigned int>{64, 128, 192, 256, 512});
}

// Of a level made in three parts, in each pass (a later one keeps the
// passes done besides, group C: its runs hold only what the blocks reach in
// the pass's range of the keys); with a window of levels; with every set a
// file and the old levels offloaded; and from the start alone, a level of
// 97 grabs.
TEST_CASE("sliding: a pause inside a move's expansion keeps what the blocks before it reach, in "
          "parts, with a window, offloaded and from the start alone",
          "[sliding][resume][keepwork][parts][window][offload][cells][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(1);
  const GridBoard small = settledHeartBoard(284);
  {
    KeepWorkHarness h(inParts(heart, 3));
    const KeepWorkMove& move = h.moves().at(12);
    REQUIRE(move.passes == 3);
    for (unsigned int pass = 0; pass < move.passes; pass++) {
      stopsOnly(h, 12, pass, everyGrab(move.grabs, 6), {2, 4, 1, 3});
    }
  }
  for (const TakeUpKind& kind : {windowed(heart), offloaded(heart)}) {
    KeepWorkHarness h(kind);
    stopsOnly(h, 12, 0, everyGrab(h.moves().at(12).grabs, 6), {4, 1, 3, 2});
  }
  {
    KeepWorkHarness h(oneEnd(small, 0));
    const std::uint64_t move = h.lastMove() - 1;
    REQUIRE(h.moves().at(move).grabs > 60);
    stopsOnly(h, move, 0, everyGrab(h.moves().at(move).grabs, 24), {3, 4, 1, 2});
  }
}

// ---------------------------------------------------------------------------
// The sidecar (D.3): partial.bin beside state.bin, which names what a pause
// kept of the level it cut short.

namespace {

using sliding::detail::readSavedParts;
using sliding::detail::SavedBlocks;
using sliding::detail::SavedParts;
using sliding::detail::writeSavedParts;

const std::string kSidecar(sliding::detail::kPartsFile);

std::string bytesOf(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::ostringstream bytes;
  bytes << in.rdbuf();
  return bytes.str();
}

void writeBytes(const std::filesystem::path& file, const std::string& bytes) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  REQUIRE(out.good());
}

// A sidecar's bytes, put together here field by field, not by the code
// under test: the first version's (group C's: finished passes only) and
// the second's (the same, then the other end's depth, the blocks of the
// pass halted, and FNV-1a of every byte before it). The numbers are the
// machine's own bytes, as in state.bin.
struct SidecarBytes {
  std::string bytes;
  template <class T>
  void put(T v) {
    bytes.append(reinterpret_cast<const char*>(&v), sizeof(T));
  }
  void text(const std::string& s) {
    put(static_cast<std::uint32_t>(s.size()));
    bytes += s;
  }
  void words(const std::vector<std::uint64_t>& w) {
    for (const std::uint64_t v : w) {
      put(v);
    }
  }
  void named(const std::vector<std::pair<std::string, std::uint64_t>>& sets) {
    put(static_cast<std::uint32_t>(sets.size()));
    for (const auto& [name, keys] : sets) {
      text(name);
      put(keys);
    }
  }
};

std::uint64_t fnv1a(const std::string& bytes) {
  std::uint64_t h = 14695981039346656037ULL;
  for (const char c : bytes) {
    h ^= static_cast<std::uint8_t>(c);
    h *= 1099511628211ULL;
  }
  return h;
}

// (the checksum of a second version's bytes put right again, after a change)
std::string summed(std::string bytes) {
  bytes.resize(bytes.size() - sizeof(std::uint64_t));
  SidecarBytes b{std::move(bytes)};
  b.put(fnv1a(b.bytes));
  return b.bytes;
}

std::string sidecarBytes(const SavedParts& p, unsigned int version) {
  SidecarBytes b;
  b.bytes = version == 1 ? "BTSLPT01" : "BTSLPT02";
  b.put(p.problemKey);
  b.put(p.searchKey);
  b.put(static_cast<std::uint32_t>(p.keyWords));
  b.put(static_cast<std::uint32_t>(p.end));
  b.put(static_cast<std::uint32_t>(p.depth));
  b.put(static_cast<std::uint32_t>(p.passes));
  b.put(static_cast<std::uint32_t>(p.nextPass));
  b.text(p.cur);
  b.put(p.curBytes);
  b.put(p.curKeys);
  b.put(p.counted);
  b.put(p.oneWayReached);
  b.put(p.oneWayNew);
  b.put(p.edgeRepeats);
  b.put(static_cast<std::uint8_t>(p.met.empty() ? 0 : 1));
  b.words(p.met);
  b.words(p.cuts);
  b.words(p.passSizes);
  b.named(p.parts);
  if (version == 1) {
    return b.bytes;
  }
  b.put(static_cast<std::uint32_t>(p.otherDepth.value_or(0)));
  b.put(static_cast<std::uint8_t>(p.blocks ? 1 : 0));
  if (p.blocks) {
    b.put(p.blocks->done);
    b.put(p.blocks->of);
    b.put(p.blocks->keys);
    b.put(static_cast<std::uint8_t>(p.blocks->next.empty() ? 0 : 1));
    b.words(p.blocks->next);
    b.named(p.blocks->runs);
    b.named(p.blocks->oneWay);
    b.put(p.blocks->flushBytes);
  }
  b.put(fnv1a(b.bytes));
  return b.bytes;
}

// A sidecar of a level made in `passes` passes and paused in pass `pass`,
// in keys of `words` words, with the blocks of that pass or without, every
// field another value.
SavedParts sampleSidecar(unsigned int words, unsigned int passes, unsigned int pass, bool blocks,
                         bool next) {
  std::uint64_t n = 0x0102030405060708ULL * words + passes;
  const auto some = [&n](std::size_t count) {
    std::vector<std::uint64_t> w(count);
    for (std::uint64_t& v : w) {
      v = (n += 0x9E3779B97F4A7C15ULL);
    }
    return w;
  };
  SavedParts p;
  p.problemKey = some(1)[0];
  p.searchKey = some(1)[0];
  p.keyWords = words;
  p.end = passes % 2;
  p.depth = 100 + words;
  p.passes = passes;
  p.nextPass = pass;
  p.cuts = some(std::size_t{passes - 1} * words);
  for (unsigned int k = 0; k < 2 * pass; k++) {
    p.parts.emplace_back("00010" + std::to_string(k) + ".keys", some(1)[0]);
  }
  p.passSizes = some(pass);
  p.counted = some(1)[0];
  p.oneWayReached = some(1)[0];
  p.oneWayNew = some(1)[0];
  p.edgeRepeats = some(1)[0];
  if (pass % 2 == 1) {
    p.met = some(words);
  }
  p.cur = "000099.keys";
  p.curBytes = some(1)[0];
  p.curKeys = some(1)[0];
  p.otherDepth = 7 + words;
  if (blocks) {
    SavedBlocks b;
    b.done = 1000 + words;
    b.of = 2000 + words;
    b.keys = some(1)[0];
    if (next) {
      b.next = some(words);
    }
    for (unsigned int k = 0; k < words; k++) {
      b.runs.emplace_back("00020" + std::to_string(k) + ".keys", some(1)[0]);
    }
    b.oneWay.emplace_back("000300.keys", some(1)[0]);
    b.flushBytes = some(1)[0];
    p.blocks = std::move(b);
  }
  return p;
}

// The files a sidecar names, each kind's.
std::vector<std::filesystem::path> runsOf(const std::filesystem::path& folder, const SavedParts& p) {
  std::vector<std::filesystem::path> files;
  if (p.blocks) {
    for (const auto* runs : {&p.blocks->runs, &p.blocks->oneWay}) {
      for (const auto& run : *runs) {
        files.push_back(folder / run.first);
      }
    }
  }
  return files;
}

std::vector<std::filesystem::path> partsOf(const std::filesystem::path& folder, const SavedParts& p) {
  std::vector<std::filesystem::path> files;
  for (const auto& part : p.parts) {
    files.push_back(folder / part.first);
  }
  return files;
}

// The names of a folder's files.
std::set<std::string> namesIn(const std::filesystem::path& folder) {
  std::set<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(folder)) {
    names.insert(e.path().filename().string());
  }
  return names;
}

// The names of the files a saved search's state names, with state.bin.
std::set<std::string> stateNames(const std::filesystem::path& folder) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  std::set<std::string> named = {"state.bin"};
  for (const sliding::detail::SavedSide& side : st.side) {
    for (const std::string& name : {side.prev, side.cur}) {
      if (!name.empty()) {
        named.insert(name);
      }
    }
    for (const auto& [level, name] : side.stored) {
      named.insert(name);
    }
    for (const auto& [level, name] : side.wall) {
      named.insert(name);
    }
  }
  named.insert(st.visitedSets.begin(), st.visitedSets.end());
  named.insert(st.goalVisitedSets.begin(), st.goalVisitedSets.end());
  return named;
}

bool says(const std::vector<std::string>& log, const std::string& text) {
  return std::ranges::any_of(
      log, [&](const std::string& line) { return line.find(text) != std::string::npos; });
}

// The search of both ends on the small board, every level in three parts.
// (Its move from 16 moves deep: four grabs a pass.)
const SlideGrabStop kInPassOne{.on = true, .move = 16, .end = -1, .pass = 1, .grabs = 2};
const SlideGrabStop kInFirstPass{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 2};

}  // namespace

// The sidecar's bytes: written and read back to the same, in keys of every
// width (one to eight words), of a level made at once and of one made in
// parts, with every block expanded (nothing to go on from) and not; and
// what is written is, byte for byte, the layout put together here by hand.
// A reader refuses every file that is not one whole sidecar of a version
// it knows: cut short anywhere, any byte of it changed, a byte more, a
// later version; and fields that say what no sidecar can. The first
// version (group C's) is still read.
TEST_CASE("sliding: the sidecar of a level a pause cut short is written and read back, in keys of "
          "every width",
          "[sliding][resume][keepwork]") {
  const ScratchDir scratch("slidesidecar");
  const std::filesystem::path dir = scratch.path();
  const std::filesystem::path file = dir / kSidecar;
  const auto reads = [&](const std::string& bytes, SavedParts& p) {
    writeBytes(file, bytes);
    return readSavedParts(dir, p);
  };

  SECTION("a round trip in every key width") {
    for (const unsigned int words : {1U, 2U, 3U, 4U, 8U}) {
      for (const SavedParts& p : {
               sampleSidecar(words, 1, 0, true, true),   // made at once, halted
               sampleSidecar(words, 1, 0, true, false),  // every block expanded
               sampleSidecar(words, 4, 0, true, true),   // in parts, the first halted
               sampleSidecar(words, 4, 3, true, true),   // a later pass halted
               sampleSidecar(words, 3, 1, false, false), // passes done only
           }) {
        INFO("keys of " << words * 64 << " bits, " << p.passes << " passes, paused in pass "
                        << p.nextPass << (p.blocks ? ", with blocks" : ""));
        std::filesystem::remove(file);
        REQUIRE(writeSavedParts(dir, p));
        SavedParts back;
        REQUIRE(readSavedParts(dir, back));
        CHECK((back == p));
        CHECK((bytesOf(file) == sidecarBytes(p, 2)));
        // (through a temporary file, gone again)
        CHECK(namesIn(dir) == std::set<std::string>{kSidecar});
      }
    }
  }

  SECTION("a file that is not a whole sidecar is refused") {
    const SavedParts p = sampleSidecar(2, 3, 2, true, true);
    const std::string whole = sidecarBytes(p, 2);
    SavedParts back;
    REQUIRE(reads(whole, back));
    CHECK((back == p));
    // cut short anywhere, and with a byte more
    for (std::size_t size = 0; size < whole.size(); size++) {
      INFO("cut to " << size << " bytes of " << whole.size());
      REQUIRE_FALSE(reads(whole.substr(0, size), back));
    }
    CHECK_FALSE(reads(whole + '\0', back));
    // any byte of it changed (the checksum tells; its own bytes too)
    for (std::size_t at = 0; at < whole.size(); at++) {
      INFO("byte " << at << " changed");
      std::string changed = whole;
      changed[at] = static_cast<char>(changed[at] ^ 0x10);
      REQUIRE_FALSE(reads(changed, back));
    }
    // a later version, whole by its checksum; and no file
    {
      std::string later = whole;
      later[7] = '3';
      CHECK_FALSE(reads(summed(later), back));
    }
    std::filesystem::remove(file);
    CHECK_FALSE(readSavedParts(dir, back));
  }

  SECTION("fields that say what no sidecar can are refused") {
    SavedParts back;
    const auto refused = [&](const std::string& what, const std::function<void(SavedParts&)>& change,
                             unsigned int passes = 3, unsigned int pass = 2) {
      INFO(what);
      SavedParts p = sampleSidecar(2, passes, pass, true, true);
      REQUIRE(reads(sidecarBytes(p, 2), back));
      change(p);
      // (the bytes whole by their checksum: it is the fields that are wrong)
      CHECK_FALSE(reads(sidecarBytes(p, 2), back));
    };
    refused("a pass past the last", [](SavedParts& p) { p.nextPass = p.passes; });
    refused("more blocks done than the level has", [](SavedParts& p) { p.blocks->done = p.blocks->of + 1; });
    refused("an end that is neither", [](SavedParts& p) { p.end = 2; });
    refused("a name longer than a file of the search's has",
            [](SavedParts& p) { p.blocks->runs.front().first = std::string(65, '7') + ".keys"; });
    refused("no pass done and no blocks", [](SavedParts& p) { p.blocks.reset(); }, 3, 0);
    refused("no pass done and a part", [](SavedParts& p) { p.parts.emplace_back("000001.keys", 5); },
            3, 0);
    // counts and flags no reader takes, the bytes changed in place
    const SavedParts p = sampleSidecar(1, 1, 0, true, true);
    const std::string whole = sidecarBytes(p, 2);
    REQUIRE(reads(whole, back));
    const auto with = [&](std::size_t at, std::uint32_t value) {
      std::string changed = whole;
      std::memcpy(changed.data() + at, &value, sizeof(value));
      return summed(changed);
    };
    // (after the signature and the two keys: the key's words, the end, the
    // depth, the passes, the pass): keys of no words and of more than 512
    // bits, no pass and more than a level is ever made in; a depth is any
    const std::size_t fields = 8 + 2 * sizeof(std::uint64_t);
    CHECK_FALSE(reads(with(fields, 0), back));
    CHECK_FALSE(reads(with(fields, 9), back));
    CHECK_FALSE(reads(with(fields + 3 * sizeof(std::uint32_t), 0), back));
    CHECK_FALSE(reads(with(fields + 3 * sizeof(std::uint32_t), 1U << 30), back));
    CHECK(reads(with(fields + 2 * sizeof(std::uint32_t), 12345), back));
    CHECK(back.depth == 12345);
    // the writer refuses what a reader would
    std::filesystem::remove(file);
    SavedParts bad = sampleSidecar(2, 3, 0, false, false);
    CHECK_FALSE(writeSavedParts(dir, bad));
    bad = sampleSidecar(2, 3, 1, true, true);
    bad.cuts.pop_back();
    CHECK_FALSE(writeSavedParts(dir, bad));
    bad = sampleSidecar(2, 3, 1, true, true);
    bad.parts.front().first = std::string(65, '1') + ".keys";
    CHECK_FALSE(writeSavedParts(dir, bad));
    bad = sampleSidecar(2, 3, 1, true, true);
    bad.blocks->next.pop_back();
    CHECK_FALSE(writeSavedParts(dir, bad));
    CHECK_FALSE(std::filesystem::exists(file));
  }

  SECTION("the first version is read") {
    for (const unsigned int words : {1U, 2U, 3U, 4U, 8U}) {
      INFO("keys of " << words * 64 << " bits");
      SavedParts p = sampleSidecar(words, 4, 3, false, false);
      p.otherDepth.reset();
      SavedParts back;
      REQUIRE(reads(sidecarBytes(p, 1), back));
      CHECK((back == p));
      CHECK_FALSE(back.otherDepth.has_value());
      CHECK_FALSE(back.blocks.has_value());
      // cut short, a byte more, and what the second version alone holds
      const std::string whole = sidecarBytes(p, 1);
      CHECK_FALSE(reads(whole.substr(0, whole.size() - 1), back));
      CHECK_FALSE(reads(whole + '\0', back));
      std::string asSecond = sidecarBytes(p, 2);
      asSecond[7] = '1';
      CHECK_FALSE(reads(asSecond, back));
      // (its levels are made in parts, a pass of them done)
      SavedParts atOnce = sampleSidecar(words, 1, 0, false, false);
      CHECK_FALSE(reads(sidecarBytes(atOnce, 1), back));
      SavedParts noneDone = sampleSidecar(words, 3, 0, false, false);
      CHECK_FALSE(reads(sidecarBytes(noneDone, 1), back));
    }
  }
}

namespace {

// A sidecar spoilt: what is done to the folder (given the sidecar as it was
// read), and what the Warning of the run that carries the search on says
// (empty: nothing is told).
struct Spoilt {
  std::string what;
  std::function<void(const std::filesystem::path&, SavedParts)> spoil;
  std::string told;
};

// (the sidecar written again, changed)
std::function<void(const std::filesystem::path&, SavedParts)> rewritten(
    void (*change)(SavedParts&)) {
  return [change](const std::filesystem::path& folder, SavedParts p) {
    change(p);
    REQUIRE(writeSavedParts(folder, p));
  };
}

const std::string kUnread = "the file could not be read, or is not this version's";
const std::string kNotWhole = " is not whole";
const std::string kNotOwn = " is not a file of its own";
const std::string kNotOfLevel = "it is not of the level the saved state names";
const std::string kNotOfPass = "what it says of the pass the pause halted is not of the level";

// The three the quick case tries, then the rest.
std::vector<Spoilt> spoiltSidecars() {
  return {
      {"cut short",
       [](const std::filesystem::path& folder, const SavedParts&) {
         std::filesystem::resize_file(folder / kSidecar,
                                      std::filesystem::file_size(folder / kSidecar) - 3);
       },
       kUnread},
      {"naming a run that is gone",
       [](const std::filesystem::path& folder, const SavedParts& p) {
         std::filesystem::remove(runsOf(folder, p).back());
       },
       kNotWhole},
      {"of a later version",
       [](const std::filesystem::path& folder, const SavedParts&) {
         std::string bytes = bytesOf(folder / kSidecar);
         bytes[7] = '3';
         writeBytes(folder / kSidecar, summed(bytes));
       },
       kUnread},
      {"with a byte of it changed",
       [](const std::filesystem::path& folder, const SavedParts&) {
         std::string bytes = bytesOf(folder / kSidecar);
         bytes[bytes.size() / 2] = static_cast<char>(bytes[bytes.size() / 2] ^ 1);
         writeBytes(folder / kSidecar, bytes);
       },
       kUnread},
      {"empty",
       [](const std::filesystem::path& folder, const SavedParts&) {
         std::filesystem::resize_file(folder / kSidecar, 0);
       },
       kUnread},
      {"naming a run cut short",
       [](const std::filesystem::path& folder, const SavedParts& p) {
         const std::filesystem::path run = runsOf(folder, p).front();
         std::filesystem::resize_file(run, std::filesystem::file_size(run) / 2);
       },
       kNotWhole},
      {"naming a run of other arrangements than it says",
       rewritten([](SavedParts& p) {
         (p.blocks->runs.empty() ? p.blocks->oneWay : p.blocks->runs).front().second++;
       }),
       kNotWhole},
      {"naming a run twice",
       rewritten([](SavedParts& p) {
         const auto& runs = p.blocks->runs.empty() ? p.blocks->oneWay : p.blocks->runs;
         p.blocks->oneWay.push_back(runs.front());
       }),
       kNotOwn},
      {"naming a file of the state's as a run",
       rewritten([](SavedParts& p) { p.blocks->runs.emplace_back(p.cur, p.curKeys); }), kNotOwn},
      {"naming a file outside the folder as a run",
       [](const std::filesystem::path& folder, SavedParts p) {
         std::filesystem::copy_file(runsOf(folder, p).front(), folder.parent_path() / "000001.keys");
         p.blocks->runs.emplace_back("../000001.keys", 1);
         REQUIRE(writeSavedParts(folder, p));
       },
       kNotOwn},
      {"of another level", rewritten([](SavedParts& p) { p.curKeys++; }), kNotOfLevel},
      {"of a state whose other end stood elsewhere",
       rewritten([](SavedParts& p) { p.otherDepth = *p.otherDepth + 1; }), kNotOfLevel},
      {"of the other end", rewritten([](SavedParts& p) { p.end = 1 - p.end; }), kNotOfLevel},
      {"of another search", rewritten([](SavedParts& p) { p.searchKey++; }),
       "it is another search's"},
      {"with an arrangement to go on from that is not the level's",
       rewritten([](SavedParts& p) { p.blocks->next.assign(p.keyWords, ~std::uint64_t{0}); }),
       kNotOfPass},
      {"with fewer arrangements expanded than lie before the one to go on from",
       rewritten([](SavedParts& p) {
         p.blocks->keys = 1;
         p.counted = p.nextPass == 0 ? 1 : p.counted;
       }),
       kNotOfPass},
      {"with every arrangement expanded, and one to go on from",
       rewritten([](SavedParts& p) {
         p.blocks->keys = p.curKeys;
         p.counted = p.curKeys;
       }),
       kNotOfPass},
      {"with a count that is not the arrangements expanded",
       rewritten([](SavedParts& p) { p.counted++; }), kNotOfPass},
      {"gone, as a build without it leaves the runs",
       [](const std::filesystem::path& folder, const SavedParts&) {
         std::filesystem::remove(folder / kSidecar);
       },
       ""},
  };
}

// The search of `h` stopped at `at`, its sidecar spoilt as `s` says, and
// carried on to the move's end: nothing is taken up, the Warning says why,
// the sidecar and every file it named are gone as the run that carries the
// search on begins to expand, every file of the state's is there, and the
// move comes to the levels of the search never stopped (carryOnIn).
void checkSpoilt(KeepWorkHarness& h, const SlideGrabStop& at, const Spoilt& s) {
  INFO("a sidecar " << s.what);
  const ScratchDir scratch("slidesidecarspoilt");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkResult r;
  const std::filesystem::path folder = h.stopIn(dir, at, r);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const SavedParts side = *r.sidecar;
  const std::vector<std::filesystem::path> runs = runsOf(folder, side);
  const std::vector<std::filesystem::path> parts = partsOf(folder, side);
  REQUIRE_FALSE(runs.empty());
  REQUIRE(side.blocks->keys > 1);
  REQUIRE(side.blocks->keys < side.curKeys);
  const std::set<std::string> ofState = stateNames(folder);
  s.spoil(folder, side);
  std::set<std::string> found;
  std::atomic<bool> looked{false};
  KeepWorkRun run;
  run.toEnd = false;
  run.carryArm = [&](SlideSearch& carried) {
    carried.onGrab = [&](std::size_t, std::size_t) {
      if (!looked.exchange(true)) {
        found = namesIn(folder);
      }
    };
  };
  const std::vector<std::string> log = h.carryOnIn(dir, r, run);
  CHECK(r.partsTakenUp == 0);
  CHECK(r.blocksTakenUp == 0);
  CHECK(says(log, "is not taken up (") == !s.told.empty());
  if (!s.told.empty()) {
    INFO("told: " << s.told);
    CHECK(says(log, s.told));
    CHECK(says(log, "): the level is made again from its first pass."));
  }
  REQUIRE(looked.load());
  CHECK(std::ranges::includes(found, ofState));
  CHECK_FALSE(found.contains(kSidecar));
  for (const auto* files : {&runs, &parts}) {
    for (const std::filesystem::path& file : *files) {
      INFO(file.string());
      CHECK_FALSE(found.contains(file.filename().string()));
    }
  }
  // (a file beside the folder is none of the search's to delete)
  if (std::filesystem::exists(dir / "000001.keys")) {
    CHECK(std::filesystem::file_size(dir / "000001.keys") > 0);
    std::filesystem::remove(dir / "000001.keys");
  }
}

// The folders a pause's save leaves at each of its steps
// (SlideSearch::onKeptSave), copies of the work folder made as it tells
// them: what a run killed at that moment leaves.
struct KillImages {
  std::filesystem::path base;
  std::vector<SlideKeptStep> steps;

  [[nodiscard]] std::filesystem::path of(SlideKeptStep step) const {
    return base / ("step" + std::to_string(static_cast<int>(step)));
  }
  // Arms the run stopped in `dir` to copy the work folder at every step.
  void arm(KeepWorkRun& run, const std::filesystem::path& dir) {
    // (`from`: a copy that is no const member, so the closures move)
    run.arm = [this, from = dir](SlideSearch& s) {
      s.onKeptSave = [this, from](SlideKeptStep step) {
        steps.push_back(step);
        std::filesystem::create_directories(base);
        std::filesystem::copy(from, of(step), std::filesystem::copy_options::recursive);
      };
    };
  }
  // A copy of the image of `step` as a work folder of its own, and the
  // search's folder in it.
  [[nodiscard]] std::pair<std::filesystem::path, std::filesystem::path> work(
      SlideKeptStep step, const std::string& name, const std::filesystem::path& folder) const {
    const std::filesystem::path dir = base / name;
    std::filesystem::copy(of(step), dir, std::filesystem::copy_options::recursive);
    return {dir, dir / folder.filename()};
  }
};

}  // namespace

// A sidecar that cannot be taken up is dropped whole, with a Warning, and
// with it every file it names (the runs, and the parts of the passes
// done): the move is made again, to the levels of the search never stopped.
// Never a file the state names, nor one outside the search's folder,
// whatever the sidecar says. Here a sidecar cut short, one naming a run
// that is gone, and a later version's; and, of a level made in parts
// paused in a later pass, a run gone: the passes done go with it.
TEST_CASE("sliding: a sidecar that cannot be taken up is dropped with the runs it names",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  const std::vector<Spoilt> spoilt = spoiltSidecars();
  KeepWorkHarness h(bothEnds(small));
  for (std::size_t k = 0; k < 3; k++) {
    checkSpoilt(h, kInFirstPass, spoilt[k]);
  }
  KeepWorkHarness parts(inParts(small, 3));
  checkSpoilt(parts, kInPassOne, spoilt[1]);
}

// The same of every way a sidecar can fail to fit: a byte changed, an empty
// file, a run cut short, of other arrangements than it says, named twice,
// a file of the state's or one outside the folder named as a run, another
// level's, another search's, the other end's, of a state whose other end
// stood elsewhere, an arrangement to go on from that is not the level's or
// not where the count says, and no sidecar at all (the runs as a build
// without it leaves them); of a level made at once and of one made in
// parts paused in a later pass.
TEST_CASE("sliding: a sidecar that cannot be taken up is dropped with the runs it names, every "
          "way it can fail to fit",
          "[sliding][resume][keepwork][parts][parallel][slow]") {
  const GridBoard small = settledHeartBoard(284);
  const std::vector<Spoilt> spoilt = spoiltSidecars();
  KeepWorkHarness h(bothEnds(small));
  KeepWorkHarness parts(inParts(small, 3));
  for (std::size_t k = 3; k < spoilt.size(); k++) {
    checkSpoilt(h, kInFirstPass, spoilt[k]);
  }
  for (const Spoilt& s : spoilt) {
    checkSpoilt(parts, kInPassOne, s);
  }
}

// The leftover sweep of the run that carries a search on keeps exactly the
// files the state names and those it took up from the sidecar, and deletes
// every other file of the folder: the runs of the pass halted (until a
// search goes on from them, D.4), a temporary file a sidecar's write cut
// short left, a key set no one names, any other file. Of a level made at
// once nothing is taken up; of one made in parts paused in a later pass,
// the parts of the passes done, the move going on from that pass.
TEST_CASE("sliding: the leftover sweep keeps the files the sidecar names and nothing else",
          "[sliding][resume][keepwork][parts][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  for (const bool inPasses : {false, true}) {
    INFO((inPasses ? "a level made in parts, paused in a later pass" : "a level made at once"));
    KeepWorkHarness h(inPasses ? inParts(small, 3) : bothEnds(small));
    const ScratchDir scratch("slidesidecarsweep");
    const std::filesystem::path dir = scratch.path() / "work";
    KeepWorkResult r;
    const std::filesystem::path folder = h.stopIn(dir, inPasses ? kInPassOne : kInFirstPass, r);
    REQUIRE(r.stopped);
    REQUIRE(r.sidecar.has_value());
    const SavedParts side = *r.sidecar;
    const std::vector<std::filesystem::path> runs = runsOf(folder, side);
    const std::vector<std::filesystem::path> parts = partsOf(folder, side);
    REQUIRE_FALSE(runs.empty());
    REQUIRE(parts.empty() != inPasses);
    // files no one names
    std::filesystem::copy_file(runs.front(), folder / "999999.keys");
    writeBytes(folder / (kSidecar + ".tmp"), bytesOf(folder / kSidecar).substr(0, 40));
    writeBytes(folder / "notes.txt", "none of the search's");
    std::set<std::string> kept = stateNames(folder);
    for (const std::filesystem::path& part : parts) {
      kept.insert(part.filename().string());
    }
    std::set<std::string> found;
    std::atomic<bool> looked{false};
    KeepWorkRun run;
    run.toEnd = false;
    run.carryArm = [&](SlideSearch& carried) {
      carried.onGrab = [&](std::size_t, std::size_t) {
        if (!looked.exchange(true)) {
          found = namesIn(folder);
        }
      };
    };
    const std::vector<std::string> log = h.carryOnIn(dir, r, run);
    REQUIRE(looked.load());
    CHECK(found == kept);
    CHECK(r.partsTakenUp == (inPasses ? 1U : 0U));
    CHECK(r.blocksTakenUp == 0);
    // (read, found whole, and let go: nothing wrong with it)
    CHECK_FALSE(says(log, "is not taken up ("));
    CHECK(says(log, "is not taken up yet: the pass is expanded again from its first block."));
    // (the runs went as they were let go, before the sweep, which took the
    // three files no one names and the sidecar of the level made at once;
    // the other's is kept until the search runs, written again without
    // the runs through a temporary file of its own, in place of the one
    // left there)
    CHECK(says(log, "Removed " + std::to_string(inPasses ? 2 : 4) +
                        " files of the stopped run that state.bin does not name:"));
  }
}

// A run killed while a pause's save keeps work of the level it cut short
// leaves a folder the next run reads safely, at every step of the save
// (the folder copied as it goes, SlideSearch::onKeptSave): once the halt's
// flush has written its runs and before the save writes anything, and once
// every set is a file, the state of before with files it does not name
// (the search saves as it runs: that state's own files are all there);
// once the state is written, the new state with the runs unnamed; then a
// sidecar's temporary file cut short, and whole, beside them; and the
// sidecar in place. Carried on, each comes to the levels of the search
// never stopped, the move made again; only the last has anything to take
// up (the passes done, of a level made in parts).
TEST_CASE("sliding: a run killed during the save of a pause that keeps work leaves a search that "
          "carries on",
          "[sliding][resume][keepwork][parts][parallel][slow]") {
  const GridBoard small = settledHeartBoard(284);
  for (const bool inPasses : {false, true}) {
    INFO((inPasses ? "a level made in parts, paused in a later pass" : "a level made at once"));
    TakeUpKind kind = everyLevelAFile(small);
    if (inPasses) {
      const auto make = kind.make;
      kind.name += ", every level in 3 parts";
      kind.make = [make](const std::filesystem::path& w) {
        SlideSearch s = make(w);
        s.parts = 3;
        return s;
      };
    }
    KeepWorkHarness h(kind);
    const ScratchDir scratch("slidesidecarkill");
    const std::filesystem::path dir = scratch.path() / "work";
    KillImages images{scratch.path() / "images", {}};
    KeepWorkRun stop;
    images.arm(stop, dir);
    KeepWorkResult r;
    const std::filesystem::path folder = h.stopIn(dir, inPasses ? kInPassOne : kInFirstPass, r, stop);
    REQUIRE(r.stopped);
    REQUIRE(r.sidecar.has_value());
    const SavedParts side = *r.sidecar;
    REQUIRE_FALSE(runsOf(folder, side).empty());
    REQUIRE(images.steps == std::vector<SlideKeptStep>{SlideKeptStep::Flushed, SlideKeptStep::Filed,
                                                       SlideKeptStep::StateWritten,
                                                       SlideKeptStep::Written});
    const std::string stateNow = bytesOf(folder / "state.bin");
    const std::string sidecarNow = bytesOf(folder / kSidecar);

    struct Killed {
      std::string when;
      SlideKeptStep step;
      // a temporary file of the sidecar's write beside it, so many bytes
      std::optional<std::size_t> temporary;
    };
    const std::vector<Killed> kills = {
        {"after the flush, before the save", SlideKeptStep::Flushed, {}},
        {"before the state is written", SlideKeptStep::Filed, {}},
        {"between the state and the sidecar", SlideKeptStep::StateWritten, {}},
        {"as the sidecar is begun", SlideKeptStep::StateWritten, 0},
        {"as the sidecar is written", SlideKeptStep::StateWritten, sidecarNow.size() / 2},
        {"before the sidecar is put in place", SlideKeptStep::StateWritten, sidecarNow.size()},
        {"after the sidecar", SlideKeptStep::Written, {}},
    };
    for (std::size_t k = 0; k < kills.size(); k++) {
      const Killed& kill = kills[k];
      INFO("killed " << kill.when);
      const auto [work, killed] = images.work(kill.step, "kill" + std::to_string(k), folder);
      if (kill.temporary) {
        writeBytes(killed / (kSidecar + ".tmp"), sidecarNow.substr(0, *kill.temporary));
      }
      // what the folder is: the state of before or the new one, the runs
      // there, and a sidecar only at the end
      const bool stateWritten = kill.step >= SlideKeptStep::StateWritten;
      const bool whole = kill.step == SlideKeptStep::Written;
      CHECK((bytesOf(killed / "state.bin") == stateNow) == stateWritten);
      CHECK(std::filesystem::exists(killed / kSidecar) == whole);
      for (const std::filesystem::path& run : runsOf(killed, side)) {
        INFO(run.string());
        CHECK(std::filesystem::exists(run));
      }
      CHECK(unnamedFiles(killed).empty() == whole);
      // (the state of before is the search at the same moves: it saves at
      // each level's end)
      CHECK(savedSets(killed, h.keyWidth()).depth == savedSets(folder, h.keyWidth()).depth);
      KeepWorkResult carried;
      carried.at = r.at;
      KeepWorkRun run;
      run.toEnd = k % 3 == 0;
      const std::vector<std::string> log = h.carryOnIn(work, carried, run);
      CHECK(carried.partsTakenUp == (whole && inPasses ? 1U : 0U));
      CHECK(carried.blocksTakenUp == 0);
      // nothing to warn of: files the state does not name are leftovers
      // (none where the sidecar was taken up: its runs went as they were
      // let go)
      CHECK_FALSE(says(log, "is not taken up ("));
      CHECK(says(log, " of the stopped run that state.bin does not name:") ==
            !(whole && inPasses));
    }
  }
}

// A build from before the sidecar's second version (group C's reader, and
// every build before it, which knows no sidecar) meets a folder this build
// saved: it does not take the sidecar for one of its own (its first check
// is the signature, which is another), so it keeps nothing of it, and its
// leftover sweep deletes every file state.bin does not name: the sidecar,
// the runs, the parts. What is left is the search at its last whole move,
// every file its state names, which carried on makes the move again, to
// the levels of the search never stopped: only the move's work is lost.
TEST_CASE("sliding: an older build sweeps the sidecar and its runs and loses only the move",
          "[sliding][resume][keepwork][parts][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  for (const bool inPasses : {false, true}) {
    INFO((inPasses ? "a level made in parts, paused in a later pass" : "a level made at once"));
    KeepWorkHarness h(inPasses ? inParts(small, 3) : bothEnds(small));
    const ScratchDir scratch("slidesidecarolder");
    const std::filesystem::path dir = scratch.path() / "work";
    KeepWorkResult r;
    const std::filesystem::path folder = h.stopIn(dir, inPasses ? kInPassOne : kInFirstPass, r);
    REQUIRE(r.stopped);
    REQUIRE(r.sidecar.has_value());
    const SavedParts side = *r.sidecar;
    // the first version's reader: its signature first, then nothing
    const std::string bytes = bytesOf(folder / kSidecar);
    REQUIRE(bytes.size() > 8);
    CHECK(bytes.substr(0, 8) != "BTSLPT01");
    CHECK(bytes.substr(0, 8) == "BTSLPT02");
    // the older sweep: every file but state.bin and those it names
    const std::set<std::string> ofState = stateNames(folder);
    std::set<std::string> swept;
    for (const std::string& name : namesIn(folder)) {
      if (!ofState.contains(name)) {
        swept.insert(name);
        std::filesystem::remove(folder / name);
      }
    }
    std::set<std::string> kept = {kSidecar};
    for (const auto* files : {&side.parts, &side.blocks->runs, &side.blocks->oneWay}) {
      for (const auto& file : *files) {
        kept.insert(file.first);
      }
    }
    CHECK(swept == kept);
    CHECK(swept.size() >= (inPasses ? 3U : 2U));
    // the search is whole: every file its state names, read back, the
    // search stopped there between two moves (levels and count)
    const SavedSets left = savedSets(folder, h.keyWidth());
    const SavedSets& before = h.between(r.at.move);
    CHECK(left.depth == before.depth);
    CHECK(left.levels == before.levels);
    CHECK(left.visited == before.visited);
    KeepWorkRun run;
    const std::vector<std::string> log = h.carryOnIn(dir, r, run);
    CHECK(r.partsTakenUp == 0);
    CHECK_FALSE(says(log, "is not taken up"));
    CHECK_FALSE(says(log, " of the stopped run that state.bin does not name:"));
  }
}

// A sidecar of the first version (group C's: the passes done alone), left
// by a build of this branch from before the second, is still taken up: the
// move goes on from the pass the pause came in. The runs that pause left
// beside it, which no first version names, are leftovers.
TEST_CASE("sliding: a sidecar of the first version is taken up",
          "[sliding][resume][keepwork][parts][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(inParts(small, 3));
  const ScratchDir scratch("slidesidecarfirst");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkResult r;
  const std::filesystem::path folder = h.stopIn(dir, kInPassOne, r);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const SavedParts side = *r.sidecar;
  REQUIRE(side.nextPass == 1);
  const std::vector<std::filesystem::path> runs = runsOf(folder, side);
  REQUIRE_FALSE(runs.empty());
  writeBytes(folder / kSidecar, sidecarBytes(side, 1));
  SavedParts first;
  REQUIRE(readSavedParts(folder, first));
  CHECK_FALSE(first.blocks.has_value());
  CHECK((first.parts == side.parts));
  std::vector<unsigned int> passes;
  KeepWorkRun run;
  run.carryArm = [&](SlideSearch& carried) {
    carried.onPart = [&](unsigned int pass, unsigned int) { passes.push_back(pass); };
  };
  const std::vector<std::string> log = h.carryOnIn(dir, r, run);
  CHECK(r.partsTakenUp == 1);
  REQUIRE_FALSE(passes.empty());
  CHECK(passes.front() == 1);
  CHECK_FALSE(says(log, "is not taken up"));
  CHECK(says(log, "Removed " + std::to_string(runs.size()) + " file"));
}

// A switch at Continue that makes another search of the saved one (a window
// of levels, the saved search to be deleted by it) drops what the pause
// kept of the move: the sidecar and its runs go before anything is made,
// and the saved search's state and levels are left as they were.
TEST_CASE("sliding: a switch to a window of levels drops the sidecar and its runs",
          "[sliding][resume][keepwork][window][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  const ScratchDir scratch("slidesidecarswitch");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkResult r;
  const std::filesystem::path folder = h.stopIn(dir, kInFirstPass, r);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const std::vector<std::filesystem::path> runs = runsOf(folder, *r.sidecar);
  REQUIRE_FALSE(runs.empty());
  const SavedSets was = savedSets(folder, h.keyWidth());
  const std::set<std::string> ofState = stateNames(folder);
  // (made, and stopped at once: the saved search is left for now)
  SlideSearch windowed = h.kind().make(dir);
  windowed.window = 3;
  windowed.windowFromSaved = true;
  windowed.maxDepth = static_cast<unsigned int>(r.at.move);
  REQUIRE_FALSE(findSlidePath(small.puz, small.pr(), *small.start, windowed).has_value());
  CHECK(windowed.resumed);
  CHECK_FALSE(windowed.convertedFrom.empty());
  REQUIRE(std::filesystem::exists(folder / "state.bin"));
  CHECK_FALSE(std::filesystem::exists(folder / kSidecar));
  for (const std::filesystem::path& run : runs) {
    INFO(run.string());
    CHECK_FALSE(std::filesystem::exists(run));
  }
  CHECK(namesIn(folder) == ofState);
  CHECK((savedSets(folder, h.keyWidth()) == was));
}
