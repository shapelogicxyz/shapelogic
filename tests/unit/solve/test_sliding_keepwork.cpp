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
// Until the sidecar names those runs and a search takes them up (D.3,
// D.4), the stop's save lets go of them and Continue makes the move again:
// the D.1 cases are the baseline D.3 to D.6 must keep, and D.4 adds that
// the work kept was used (KeepWorkResult::blocksTakenUp).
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
#include <filesystem>
#include <mutex>
#include <set>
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
