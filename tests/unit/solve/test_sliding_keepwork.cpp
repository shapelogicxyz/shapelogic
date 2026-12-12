// SPDX-License-Identifier: GPL-3.0-or-later
// A search stopped inside a move's expansion and carried on comes to what
// the same search never stopped comes to
// (docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, group D, D.1): the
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
// the save leaves, an older build, a switch).
//
// The run that carries the search on goes on from what the pause kept
// (D.4): it reads and checks the sidecar, expands the rest of the pass from
// the arrangement the pause left it at, and gives the runs kept to the
// pass's merges with its own. The harness checks of every stop that what
// was kept was taken up and nothing of it expanded again
// (KeepWorkHarness::checkTakenUp), and the cases after the sidecar's are of
// the move going on: a second and a third pause in the same pass, a stop
// that comes before the move goes on, a run killed in the move that goes
// on, and every way the work kept is dropped instead (D.5: a switch, a
// conversion, other options).
//
// The disk of that work (D.6, the last cases): the stop's save without it
// where it cannot be written with it, a write that fails in the move, the
// disk check before the move goes on, and the work told and dropped.
//
// Work the user was told is kept and that is not after all (Audit D): the
// cases of a flush, a save and a sidecar that cannot be written, and of a
// write that fails in a move carried on, check the log's Warning word for
// word, and that the stop tells the move no longer.
#include "keepwork_harness.h"
#include "slide_levels_test_helpers.h"
#include "sliding_test_helpers.h"

#include "../scratch_dir.h"

#include "shapelogic/base/error.h"
#include "shapelogic/base/file_lock.h"
#include "shapelogic/base/log_line.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/solve/slide_levels.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_container_properties.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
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
// window of levels, made from a saved search of the board's own in the
// work folder (Continue's switch), which it deletes once it no longer needs
// it.
SlideSearch relaxedFromSaved(const std::filesystem::path& work) {
  SlidingOptions o;
  o.nested = true;
  o.grid = 6;
  o.efficiency = true;
  o.windowFromSaved = true;
  o.workDir = work.string();
  SlideSearch s = slideSearchFor(o, 6);
  s.threads = 2;
  return s;
}

// That search carried on from the board's own search saved `depth` moves
// deep (made first in the work folder, and kept: keepSaved).
TakeUpKind relaxedCarry(const GridBoard& g, unsigned int depth) {
  return {"the relaxed puzzle's, carried on from " + std::to_string(depth) + " moves", &g,
          [](const std::filesystem::path& w) {
            SlideSearch s = relaxedFromSaved(w);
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
// the runs stopped going 1, 2, 3, 4 in turn and those of the runs that
// carry on 2, 4, 1, 3 and then on by one each round (so every pair comes
// up), and only every `toEnd`th stop (and those of the last move) carried
// on to the search's end. Every third stop that leaves the pass four grabs
// or more is paused again in the same pass before it is carried on: once
// before anything more is expanded and once a grab later, or only the
// latter. (After a stop that had expanded nothing of a first pass, which
// keeps nothing, that is a pause in a pass made from its first block by a
// run that carries the search on. Not in the last move of a search from
// the start alone: a stop past its first grab may find the goal reached,
// and then keeps nothing.)
unsigned int sweep(KeepWorkHarness& h, const std::vector<SlideGrabStop>& points,
                   unsigned int toEnd = 1) {
  unsigned int setForSet = 0;
  for (std::size_t k = 0; k < points.size(); k++) {
    KeepWorkRun run;
    run.stopThreads = static_cast<unsigned int>(1 + k % 4);
    run.carryThreads = static_cast<unsigned int>(1 + (2 * k + 1 + k / 4) % 4);
    run.toEnd = k % toEnd == 0;
    const KeepWorkMove& move = h.moves().at(points[k].move);
    const bool goalInMove = !h.fromGoal() && points[k].move == h.lastMove();
    if (k % 3 == 1 && points[k].grabs + 4 <= move.grabs && !goalInMove) {
      run.again = k % 2 == 0 ? std::vector<std::size_t>{1} : std::vector<std::size_t>{0, 1};
    }
    const KeepWorkResult r = h.stopAndCarryOn(points[k], run);
    CHECK(r.stopped);
    CHECK(r.pauses == 1 + run.again.size());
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

// A search's log as the cases below watch it (SlideSearch::onLog): each
// line with its level.
using LeveledLog = std::vector<std::pair<LogLevel, std::string>>;

// The level search's line for work of the move from `made` moves deep that
// a pause was to keep and could not, for `why`: all of the move's work, or
// with `rest` only the newest of it, the rest staying kept.
std::string unkeptLine(std::uint64_t made, const std::string& why, bool rest = false) {
  const std::string move = "move " + std::to_string(made + 1);
  return rest ? "Some of the work of " + move + " could not be kept (" + why +
                    "): the search is saved with the rest of it, and goes on from there when it "
                    "is carried on."
              : "The work of " + move + " could not be kept (" + why +
                    "): the search is saved at its last whole move, and that move is made again "
                    "when it is carried on.";
}

// Its `why` for a pause's flush that could not write its runs in `folder`.
std::string flushWhy(const std::filesystem::path& folder) {
  return "its files could not be written in " + folder.string() + "; the disk may be full";
}

// `log` says once that work of a move could not be kept: `line`, a Warning,
// and no other line of any level says so.
void checkUnkeptOnce(const LeveledLog& log, const std::string& line) {
  std::string said;
  std::ptrdiff_t lines = 0;
  for (const auto& [level, text] : log) {
    if (text.find("could not be kept") != std::string::npos) {
      lines++;
      said += std::string(logLevelName(level)) + ": " + text + "\n";
    }
  }
  INFO("said: " << said);
  CHECK(lines == 1);
  CHECK(std::ranges::count(log, std::pair{LogLevel::Warning, line}) == 1);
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
    // (the stop cuts the move short, and Continue goes on from the blocks
    // the pause kept of it, with whatever threads)
    CHECK(r.levelCut);
    CHECK(r.partsKept == 0);
    CHECK(r.blocksTakenUp == r.blocksTaken);
    CHECK(r.keysTakenUp > 0);
    CHECK(r.takenUpRest > 0);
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
    const SlideGrabStop at{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 2};
    for (const unsigned int threads : {1U, 3U}) {
      INFO(threads << " threads");
      std::mutex logMutex;
      LeveledLog log;
      std::filesystem::path folder;
      // (told to a progress of the case's own, which outlives the run: the
      // flush tells the move as kept, and no longer once it has failed,
      // which is before the log says so)
      SlideStopProgress told;
      std::optional<std::uint64_t> moveAsSaid;
      bool flushingAsSaid = true;
      KeepWorkRun run;
      run.stopThreads = threads;
      run.keeps = false;
      // (the search keeps its sets in memory: the first file it writes is
      // the first run of the pause's, which fails; the save's are written)
      run.arm = [&](SlideSearch& s) {
        s.failWriteAt = 1;
        s.failWriteOnce = true;
        s.stopProgress = &told;
        folder = std::filesystem::path(s.workDir) /
                 searchName(small.puz, small.pr(), *small.start, s).folder;
        s.onLog = [&](LogLevel level, const std::string& line) {
          const std::lock_guard<std::mutex> lock(logMutex);
          if (line.find("could not be kept") != std::string::npos) {
            moveAsSaid = told.move.load();
            flushingAsSaid = told.flushing.load();
          }
          log.emplace_back(level, line);
        };
      };
      // (the harness checks of the stop that its store holds no failed
      // write: the flush's is taken back, SlideSearch::storeFailure)
      const KeepWorkResult r = h.stopAndCarryOn(at, run);
      CHECK(r.stopped);
      CHECK(r.levelCut);
      const std::lock_guard<std::mutex> lock(logMutex);
      // the stop told the work as kept, so a Warning says it is not, in
      // the log's usual words, and the stop tells the move no longer
      checkUnkeptOnce(log, unkeptLine(at.move, flushWhy(folder)));
      CHECK(told.flushTotalBytes.load() > 0);
      CHECK(moveAsSaid == std::optional<std::uint64_t>{0});
      CHECK_FALSE(flushingAsSaid);
      CHECK(told.move.load() == 0);
    }
  }
}

// A pause told to keep nothing of the move it cut short (SlideSearch::
// dropKept; SLIDE-PAUSE-KEEP-WORK-PLAN, D.7: the app's Drop This Move and
// Quit Now): whether the drop comes before the pause, while its flush
// waits to write, or while its save writes the state with the work kept,
// the search is saved at its last whole move with nothing of that move in
// its folder (no sidecar, no file the state does not name), the log says
// so once, and carried on it comes to the levels of the search never
// paused.
TEST_CASE("sliding: a pause told to drop its move keeps nothing of it whenever the drop comes",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  const SlideGrabStop at{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 2};
  const StopSource drop;
  std::mutex logMutex;
  std::vector<std::string> log;
  std::atomic<unsigned int> unsaved{0};
  const auto watch = [&](SlideSearch& s) {
    s.dropKept = drop.token();
    s.onLog = [&](LogLevel, const std::string& line) {
      const std::lock_guard<std::mutex> lock(logMutex);
      log.push_back(line);
    };
  };
  KeepWorkRun run;
  run.stopThreads = 2;
  run.keeps = false;

  SECTION("before the pause") {
    drop.request(StopKind::Pause);
    run.arm = watch;
    const KeepWorkResult r = h.stopAndCarryOn(at, run);
    CHECK(r.stopped);
    CHECK(r.levelCut);
  }

  SECTION("while its flush waits to write") {
    // (the flush waits a minute, as the tests' pace has it, unless the drop
    // ends it: nothing of it is written then; told to a progress of the
    // case's own, which outlives the run)
    SlideStopProgress told;
    std::jthread dropper;
    run.arm = [&](SlideSearch& s) {
      watch(s);
      s.flushPaceMs = 60'000;
      s.stopProgress = &told;
      dropper = std::jthread([&] {
        for (int i = 0; i < 30'000 && !told.flushing.load(); i++) {
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        drop.request(StopKind::Pause);
      });
    };
    const KeepWorkResult r = h.stopAndCarryOn(at, run);
    dropper.join();
    CHECK(r.stopped);
    CHECK(told.flushTotalBytes.load() > 0);
    CHECK(told.flushDoneBytes.load() == 0);
    CHECK_FALSE(told.flushing.load());
    CHECK(told.move.load() == 0);
  }

  SECTION("while its save writes the state") {
    // (told as the save's fallback is: the work goes, and the state written
    // with it stands, the sidecar alone naming that work)
    run.arm = [&](SlideSearch& s) {
      watch(s);
      // (the level search's own proof of what the pause kept is made before
      // the save, of work that is then dropped: the case's checks of a
      // pause that keeps nothing look for none)
      s.proveBlocksKept = false;
      s.onKeptSave = [&](SlideKeptStep step) {
        if (step == SlideKeptStep::Flushed) {
          drop.request(StopKind::Pause);
        }
        if (step == SlideKeptStep::Unsaved) {
          unsaved++;
        }
      };
    };
    const KeepWorkResult r = h.stopAndCarryOn(at, run);
    CHECK(r.stopped);
    CHECK(unsaved.load() == 1);
  }

  const std::lock_guard<std::mutex> lock(logMutex);
  CHECK(std::ranges::count_if(log, [](const std::string& line) {
          return line.find("is dropped, as asked") != std::string::npos;
        }) == 1);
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

  SECTION("a drop of the move ends it, as an abort does") {
    // (SlideSearch::dropKept, D.7: the pause goes on, its flush cut short)
    RunBuilder<std::uint64_t> b(store, cap);
    for (const std::uint64_t k : scattered(3 * piece + 1000, 8 * piece)) {
      REQUIRE(b.emit(k));
    }
    const std::uint64_t held = b.held();
    const StopSource stop;
    stop.request(StopKind::Pause);
    const StopSource drop;
    drop.request(StopKind::Pause);
    std::atomic<std::uint64_t> written{0};
    REQUIRE(b.keep(stop.token(), &written, drop.token()) ==
            RunBuilder<std::uint64_t>::Kept::Aborted);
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
  KeepWorkHarness::checkTakenUp(r, std::nullopt);
  CHECK_FALSE(says(log, " goes on where the pause left its expansion: "));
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
  // Arms the run stopped in `dir` to copy the work folder at every step;
  // with `again`, the runs that pause the same pass again
  // (KeepWorkRun::armAgain).
  void arm(KeepWorkRun& run, const std::filesystem::path& dir, bool again = false) {
    // (`from`: a copy that is no const member, so the closures move)
    (again ? run.armAgain : run.arm) = [this, from = dir](SlideSearch& s) {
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
// files the state names and those it took up from the sidecar (the runs of
// the pass halted, the parts of the passes done, and the sidecar itself,
// which stays until the pass the move goes on with is expanded), and
// deletes every other file of the folder: a temporary file a sidecar's
// write cut short left, a key set no one names, any other file. Of a level
// made at once and of one made in parts paused in a later pass, the move
// going on from the arrangement the pause left it at.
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
    kept.insert(kSidecar);
    for (const auto* files : {&parts, &runs}) {
      for (const std::filesystem::path& file : *files) {
        kept.insert(file.filename().string());
      }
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
    // (looked at as the pass the move goes on with takes its first grab:
    // the sidecar and all it names are still there, as the pause left them)
    REQUIRE(looked.load());
    CHECK(found == kept);
    CHECK(r.partsTakenUp == (inPasses ? 1U : 0U));
    CHECK(r.blocksTakenUp == side.blocks->done);
    KeepWorkHarness::checkTakenUp(r, side);
    CHECK_FALSE(says(log, "is not taken up ("));
    CHECK(says(log, " goes on where the pause left its expansion: "));
    // (the sweep took the three files no one names)
    CHECK(says(log, "Removed 3 files of the stopped run that state.bin does not name:"));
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
// never stopped; only the last has anything to take up (the blocks of the
// pass halted, and the passes done of a level made in parts), the others
// make the move again.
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
      CHECK(carried.blocksTakenUp == (whole ? side.blocks->done : 0));
      KeepWorkHarness::checkTakenUp(carried,
                                    whole ? std::optional<SavedParts>(side) : std::nullopt);
      // nothing to warn of: files the state does not name are leftovers
      // (none where the sidecar is in place: it names them all)
      CHECK_FALSE(says(log, "is not taken up ("));
      CHECK(says(log, " of the stopped run that state.bin does not name:") == !whole);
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
    KeepWorkHarness::checkTakenUp(r, std::nullopt);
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

namespace {

// A copy of the work folder `dir` as a work folder of its own beside it,
// and the search's folder `folder` in it.
std::pair<std::filesystem::path, std::filesystem::path> copyOfWork(
    const std::filesystem::path& dir, const std::filesystem::path& folder,
    const std::string& name) {
  const std::filesystem::path copy = dir.parent_path() / name;
  std::filesystem::copy(dir, copy, std::filesystem::copy_options::recursive);
  return {copy, copy / folder.filename()};
}

}  // namespace

namespace {

// The search of `kind` on the small board paused in the move from 16 moves
// deep (`pass`, after `grabs` grabs), paused again before anything more is
// expanded, a third time a grab later, and carried on: each pause keeps
// what the one before kept with what its run expanded, and the run that
// carries the search on takes up what the third kept. Whether the second
// pause left the move to go on from inside a block (more arrangements
// expanded than the blocks before it can hold).
bool pausedThrice(const TakeUpKind& kind, unsigned int pass, std::size_t grabs,
                  unsigned int carryThreads, bool toEnd) {
  KeepWorkHarness h(kind);
  const KeepWorkMove& move = h.moves().at(16);
  REQUIRE(move.blocks >= 25);
  const ScratchDir scratch("slidekeepagain");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkRun run;
  run.stopThreads = 3;
  run.carryThreads = carryThreads;
  run.toEnd = toEnd;
  KeepWorkResult r;
  const SlideGrabStop at{.on = true, .move = 16, .end = move.end, .pass = pass, .grabs = grabs};
  (void)h.stopIn(dir, at, r, run);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const SavedParts first = *r.sidecar;
  REQUIRE(first.blocks->keys > 0);
  // before anything more is expanded: the same work, kept again
  h.stopAgainIn(dir, r, 0, run);
  REQUIRE(r.sidecar.has_value());
  CHECK(r.pauses == 2);
  CHECK(r.sidecar->blocks->keys == first.blocks->keys);
  CHECK(r.sidecar->blocks->next == first.blocks->next);
  CHECK((r.sidecar->blocks->runs == first.blocks->runs));
  CHECK((r.sidecar->blocks->oneWay == first.blocks->oneWay));
  CHECK(r.sidecar->counted == first.counted);
  CHECK((r.sidecar->parts == first.parts));
  CHECK(r.partsKept == first.nextPass);
  // (the blocks before the one the move goes on in hold kBlockKeys
  // arrangements each at the most: more arrangements expanded than that
  // many, and the one it goes on from lies inside its block)
  REQUIRE(r.blocksKept.has_value());
  const bool insideABlock =
      r.blocksKept->keys > r.blocksKept->blocks * std::uint64_t{levels::kBlockKeys};
  // a grab later: more of it, the work before with it
  h.stopAgainIn(dir, r, 1, run);
  REQUIRE(r.sidecar.has_value());
  CHECK(r.pauses == 3);
  CHECK(r.sidecar->blocks->keys > first.blocks->keys);
  CHECK(r.sidecar->blocks->keys < r.sidecar->curKeys);
  CHECK(r.sidecar->blocks->runs.size() + r.sidecar->blocks->oneWay.size() >
        first.blocks->runs.size() + first.blocks->oneWay.size());
  CHECK(r.partsKept == first.nextPass);
  const SavedParts third = *r.sidecar;
  const std::vector<std::string> log = h.carryOnIn(dir, r, run);
  KeepWorkHarness::checkTakenUp(r, third);
  CHECK(r.keysTakenUp == third.blocks->keys);
  CHECK_FALSE(says(log, "is not taken up ("));
  CHECK(says(log, " goes on where the pause left its expansion: "));
  return insideABlock;
}

}  // namespace

// A move paused again in the same pass, and a third time, goes on each time
// from the arrangement the pause before left it at (D.4): what each pause
// keeps is what was taken up with what the run expanded after it, the
// level's totals right (the harness checks each pause as it checks the
// first, by the level search's own proof and by the sidecar), and the
// search carried on from the last comes to the levels of the one never
// stopped. Once before anything more is expanded and once a grab later, of
// a level made at once that is in memory at the first pause.
TEST_CASE("sliding: a move paused again and again in the same pass goes on from where each "
          "pause left it",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  (void)pausedThrice(bothEnds(small), 0, 2, 4, true);
}

// The same of a level that is a file from the first pause on, and in a
// later pass of a level made in parts, which is in memory as its parts
// joined, their blocks as they are (two grabs of it taken, past where its
// first part ends in a short block: the save cuts the level into other
// blocks, and the arrangement the move goes on from lies inside one). And
// through the harness's own sweep, the levels the runs told checked too:
// paused three times in the move that ends the search.
TEST_CASE("sliding: a move paused again and again in the same pass goes on from where each "
          "pause left it, in files and in parts",
          "[sliding][resume][keepwork][parts][parallel][slow]") {
  const GridBoard small = settledHeartBoard(284);
  (void)pausedThrice(everyLevelAFile(small), 0, 1, 1, false);
  // (the level joined of its parts was cut anew by the save)
  CHECK(pausedThrice(inParts(small, 3), 1, 2, 4, false));

  KeepWorkHarness h(bothEnds(small));
  KeepWorkRun run;
  run.stopThreads = 2;
  run.carryThreads = 3;
  run.again = {1, 0};
  const KeepWorkResult r = h.stopAndCarryOn(
      {.on = true, .move = h.lastMove(), .end = -1, .pass = 0, .grabs = 1}, run);
  CHECK(r.stopped);
  CHECK(r.pauses == 3);
  CHECK(r.blocksTakenUp > r.blocksTaken);
}

// A stop that comes before the move goes on (a pause asked as the search is
// carried on) keeps what the pause before it kept: the search is saved as
// it was, the sidecar written again beside the state naming the same runs,
// nothing expanded, and the next run goes on from them.
TEST_CASE("sliding: a stop before the move goes on keeps what the pause kept",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  const ScratchDir scratch("slidekeepbefore");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkResult r;
  const std::filesystem::path folder = h.stopIn(dir, kInFirstPass, r);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const SavedParts side = *r.sidecar;
  const std::vector<std::filesystem::path> runs = runsOf(folder, side);
  REQUIRE_FALSE(runs.empty());
  const SavedSets was = savedSets(folder, h.keyWidth());
  const StopSource stop;
  stop.request(StopKind::Pause);
  SlideSearch s = h.kind().make(dir);
  s.stop = stop.token();
  std::atomic<unsigned int> grabs{0};
  s.onGrab = [&](std::size_t, std::size_t) { grabs.fetch_add(1); };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK(s.resumed);
  CHECK(s.saved);
  CHECK(s.depth == r.at.move);
  CHECK(grabs.load() == 0);
  // (read and held, never gone on from)
  CHECK(s.blocksTakenUp == 0);
  CHECK(s.keysTakenUp == 0);
  REQUIRE(s.blocksKept.has_value());
  CHECK(s.blocksKept->saved);
  CHECK(s.blocksKept->keys == side.blocks->keys);
  SavedParts now;
  REQUIRE(readSavedParts(folder, now));
  CHECK((now == side));
  for (const std::filesystem::path& run : runs) {
    INFO(run.string());
    CHECK(std::filesystem::exists(run));
  }
  CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
  const SavedSets left = savedSets(folder, h.keyWidth());
  CHECK(left.depth == was.depth);
  CHECK(left.levels == was.levels);
  CHECK(left.visited == was.visited);
  const std::vector<std::string> log = h.carryOnIn(dir, r);
  KeepWorkHarness::checkTakenUp(r, side);
  CHECK(r.blocksTakenUp == side.blocks->done);
  CHECK_FALSE(says(log, "is not taken up ("));
}

// A second pause whose last runs cannot be written (the disk fills as the
// pause writes them) keeps what the first pause kept, as it was: the work
// taken up is still everything before the arrangement the move went on
// from, its runs untouched, and only what this run expanded is lost, which
// a Warning says (the stop told it as kept); the stop goes on telling the
// move, whose earlier work its save writes.
TEST_CASE("sliding: a second pause that cannot write its runs keeps what was taken up",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(everyLevelAFile(small));
  const ScratchDir scratch("slidekeepnowrite");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkResult r;
  const SlideGrabStop at{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 1};
  const std::filesystem::path folder = h.stopIn(dir, at, r);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const SavedParts side = *r.sidecar;
  REQUIRE_FALSE(runsOf(folder, side).empty());
  // (the search's levels are files and nothing waits to go into its
  // visited sets, so the first file this run writes is a run of its
  // pause's, which fails once)
  SlideSearch s = h.kind().make(dir);
  s.stopAtGrab = at;
  s.maxDepth = static_cast<unsigned int>(at.move + 1);
  s.proveBlocksKept = true;
  s.failWriteAt = 1;
  s.failWriteOnce = true;
  SlideStopProgress told;
  s.stopProgress = &told;
  std::mutex logMutex;
  LeveledLog log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.emplace_back(level, line);
  };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  REQUIRE(s.grabStopped.has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK(s.saved);
  CHECK(s.depth == at.move);
  CHECK(s.storeFailure == SlideOutcome::NoPath);
  checkUnkeptOnce(log, unkeptLine(at.move, flushWhy(folder), true));
  CHECK(told.flushTotalBytes.load() > 0);
  CHECK(told.move.load() == at.move + 1);
  // what was taken up, and nothing of what this run expanded after it
  CHECK(s.keysTakenUp == side.blocks->keys);
  CHECK(s.takenUpRest > 0);
  REQUIRE(s.blocksKept.has_value());
  CHECK(s.blocksKept->saved);
  CHECK(s.blocksKept->keys == side.blocks->keys);
  CHECK(s.blocksKept->next == side.blocks->next);
  REQUIRE(s.blocksProof.has_value());
  CHECK(s.blocksProof->checked);
  CHECK(s.blocksProof->wholeChecked);
  CHECK_THAT(s.blocksProof->wrong, Catch::Matchers::IsEmpty());
  SavedParts now;
  REQUIRE(readSavedParts(folder, now));
  CHECK(now.counted == side.counted);
  CHECK(now.blocks->keys == side.blocks->keys);
  CHECK(now.blocks->next == side.blocks->next);
  CHECK((now.blocks->runs == side.blocks->runs));
  CHECK((now.blocks->oneWay == side.blocks->oneWay));
  CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
  const std::vector<std::string> carried = h.carryOnIn(dir, r);
  KeepWorkHarness::checkTakenUp(r, now);
  CHECK_FALSE(says(carried, "is not taken up ("));
}

// A run killed in the move that goes on from what a pause kept leaves a
// folder the next run reads safely (D.4), the search saved as it runs (so
// that the merge into the visited sets beside the move deletes no set the
// state names). The sidecar and every file it names stay as the pause left
// them until the pass the move goes on with is expanded: killed as the
// search is taken up, or once that pass is expanded, the folder is the
// pause's with leftovers, and the next run takes the same work up again;
// killed once the sidecar is gone (it goes before the pass's merges take
// the runs), the runs are leftovers and the move is made again. And killed
// during the save of a second pause in the pass: the first pause's sidecar
// is in place, beside the state of before or the new one, until the second's
// replaces it at one stroke, and names only files that are as they were, so
// the next run goes on from the first pause's work, or from both.
TEST_CASE("sliding: a run killed in the move that goes on from what a pause kept leaves a "
          "search that carries on",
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
    const ScratchDir scratch("slidekeepkill");
    const std::filesystem::path dir = scratch.path() / "work";
    KeepWorkResult r;
    const SlideGrabStop at{.on = true,
                           .move = 16,
                           .end = -1,
                           .pass = inPasses ? 1U : 0U,
                           .grabs = 1};
    const std::filesystem::path folder = h.stopIn(dir, at, r);
    REQUIRE(r.stopped);
    REQUIRE(r.sidecar.has_value());
    const SavedParts side = *r.sidecar;
    const std::vector<std::filesystem::path> runs = runsOf(folder, side);
    REQUIRE_FALSE(runs.empty());
    REQUIRE(partsOf(folder, side).empty() != inPasses);
    const std::string stateThen = bytesOf(folder / "state.bin");
    const std::string sidecarThen = bytesOf(folder / kSidecar);

    {
      INFO("killed in the run that carries it on");
      const auto [work, taken] = copyOfWork(dir, folder, "carried");
      std::vector<SlideTakeUpStep> steps;
      const auto image = [&](SlideTakeUpStep step) {
        return scratch.path() / ("takeup" + std::to_string(static_cast<int>(step)));
      };
      KeepWorkRun run;
      run.toEnd = false;
      run.carryArm = [&, from = work](SlideSearch& s) {
        s.onKeptTakeUp = [&, from](SlideTakeUpStep step) {
          steps.push_back(step);
          std::filesystem::copy(from, image(step), std::filesystem::copy_options::recursive);
        };
      };
      KeepWorkResult carried;
      carried.at = r.at;
      (void)h.carryOnIn(work, carried, run);
      KeepWorkHarness::checkTakenUp(carried, side);
      REQUIRE(steps == std::vector<SlideTakeUpStep>{SlideTakeUpStep::TakenUp,
                                                    SlideTakeUpStep::Expanded,
                                                    SlideTakeUpStep::Forgotten});
      for (const SlideTakeUpStep step : steps) {
        INFO("killed at step " << static_cast<int>(step) << " of the take-up");
        const std::filesystem::path killed = image(step) / folder.filename();
        const bool named = step != SlideTakeUpStep::Forgotten;
        // the pause's state, its sidecar until it is forgotten, and every
        // file it named, there in each
        CHECK((bytesOf(killed / "state.bin") == stateThen));
        CHECK(std::filesystem::exists(killed / kSidecar) == named);
        if (named) {
          CHECK((bytesOf(killed / kSidecar) == sidecarThen));
        }
        for (const auto& files : {runsOf(killed, side), partsOf(killed, side)}) {
          for (const std::filesystem::path& file : files) {
            INFO(file.string());
            CHECK(std::filesystem::exists(file));
          }
        }
        KeepWorkResult again;
        again.at = r.at;
        KeepWorkRun rest;
        rest.toEnd = step == SlideTakeUpStep::Expanded;
        const std::vector<std::string> log = h.carryOnIn(image(step), again, rest);
        KeepWorkHarness::checkTakenUp(again,
                                      named ? std::optional<SavedParts>(side) : std::nullopt);
        CHECK(again.blocksTakenUp == (named ? side.blocks->done : 0));
        CHECK_FALSE(says(log, "is not taken up ("));
        if (!named) {
          // (the runs and parts no sidecar names: leftovers)
          CHECK(says(log, " of the stopped run that state.bin does not name:"));
        }
      }
    }

    {
      INFO("killed during the save of a second pause in the pass");
      const auto [work, paused] = copyOfWork(dir, folder, "again");
      KillImages images{scratch.path() / "againimages", {}};
      KeepWorkRun stop;
      images.arm(stop, work, true);
      KeepWorkResult second = r;
      h.stopAgainIn(work, second, 1, stop);
      REQUIRE(second.sidecar.has_value());
      const SavedParts both = *second.sidecar;
      REQUIRE(both.blocks->keys > side.blocks->keys);
      const std::string sidecarNow = bytesOf(paused / kSidecar);
      REQUIRE(sidecarNow != sidecarThen);
      REQUIRE(images.steps == std::vector<SlideKeptStep>{SlideKeptStep::Flushed,
                                                         SlideKeptStep::Filed,
                                                         SlideKeptStep::StateWritten,
                                                         SlideKeptStep::Written});
      for (std::size_t k = 0; k < images.steps.size(); k++) {
        const SlideKeptStep step = images.steps[k];
        INFO("killed at step " << static_cast<int>(step) << " of the second pause's save");
        const auto [killedWork, killed] = images.work(step, "againkill" + std::to_string(k), folder);
        const bool whole = step == SlideKeptStep::Written;
        // a sidecar in place in each: the first pause's, then the second's
        REQUIRE(std::filesystem::exists(killed / kSidecar));
        CHECK((bytesOf(killed / kSidecar) == (whole ? sidecarNow : sidecarThen)));
        for (const std::filesystem::path& run : runsOf(killed, whole ? both : side)) {
          INFO(run.string());
          CHECK(std::filesystem::exists(run));
        }
        // (the second pause's own runs are named by its sidecar alone)
        CHECK(unnamedFiles(killed).empty() == whole);
        KeepWorkResult carried;
        carried.at = r.at;
        KeepWorkRun rest;
        rest.toEnd = k % 2 == 1;
        const std::vector<std::string> log = h.carryOnIn(killedWork, carried, rest);
        KeepWorkHarness::checkTakenUp(carried, whole ? both : side);
        CHECK(carried.keysTakenUp == (whole ? both : side).blocks->keys);
        CHECK_FALSE(says(log, "is not taken up ("));
        CHECK(says(log, " of the stopped run that state.bin does not name:") == !whole);
      }
    }
  }
}

// An end's first level after a carry (the relaxed puzzle's search carried
// on from the board's own: every arrangement of that level is looked up in
// the wall, by its merges) goes on from what a pause kept of its first
// pass, as any level does: the merges are all still to come when the pass
// goes on, so what they find in the wall is what a level never stopped
// finds (the harness compares the levels, the count and the one-way
// repeats). Each end's first level, paused once and twice. Made in parts, a
// later pass of that level keeps nothing (its passes done are never kept,
// and the blocks of one pass alone are no use): the level is made again
// from its first pass.
TEST_CASE("sliding: an end's first level after a carry goes on from what a pause kept of its "
          "first pass",
          "[sliding][resume][keepwork][window][relaxed][carry][cells][parts][parallel][slow]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  {
    KeepWorkHarness h(relaxedCarry(wide, 16));
    REQUIRE(h.moves().begin()->first == 16);
    REQUIRE(h.lastMove() == 18);
    for (const std::uint64_t move : {16U, 17U}) {
      REQUIRE(h.moves().at(move).grabs == 2);
      KeepWorkRun run;
      run.stopThreads = move == 16 ? 1 : 3;
      run.carryThreads = move == 16 ? 4 : 2;
      run.toEnd = move == 17;
      if (move == 17) {
        run.again = {0};
      }
      const KeepWorkResult r =
          h.stopAndCarryOn({.on = true, .move = move, .end = -1, .pass = 0, .grabs = 1}, run);
      CHECK(r.stopped);
      CHECK(r.blocksTakenUp == sliding::detail::kBlocksPerGrab);
      CHECK(r.keysTakenUp > 0);
      CHECK(r.takenUpRest > 0);
    }
  }
  {
    TakeUpKind kind = relaxedCarry(wide, 16);
    const auto make = kind.make;
    kind.name += ", every level in 3 parts";
    kind.make = [make](const std::filesystem::path& w) {
      SlideSearch s = make(w);
      s.parts = 3;
      return s;
    };
    KeepWorkHarness h(kind);
    REQUIRE(h.moves().at(16).passes == 3);
    REQUIRE(h.moves().at(16).grabs == 2);
    KeepWorkRun none;
    none.keeps = false;
    none.toEnd = false;
    const KeepWorkResult later =
        h.stopAndCarryOn({.on = true, .move = 16, .end = -1, .pass = 1, .grabs = 1}, none);
    CHECK(later.stopped);
    CHECK(later.partsKept == 0);
    CHECK_FALSE(later.sidecar.has_value());
    CHECK(later.blocksTakenUp == 0);
    CHECK(later.partsTakenUp == 0);
    const KeepWorkResult first =
        h.stopAndCarryOn({.on = true, .move = 16, .end = -1, .pass = 0, .grabs = 1});
    CHECK(first.stopped);
    CHECK(first.partsKept == 0);
    CHECK(first.blocksTakenUp == sliding::detail::kBlocksPerGrab);
    CHECK(first.partsTakenUp == 0);
  }
}

namespace {

// The move the cases of a switch pause in, on the wide board: the board's
// own search 16 moves deep expands its goal end's level, 17 blocks (three
// grabs), and the pause comes after the first grab.
constexpr unsigned int kSwitchMove = 16;

// A search in a work folder.
using SearchIn = std::function<SlideSearch(const std::filesystem::path& work)>;

// A switch at Continue (D.5): the saved search, and the search the switch
// makes of it.
struct SwitchCase {
  std::string what;
  SearchIn saved;
  SearchIn switched;
};

// The board's own search of the wide board, every level kept; in ranked
// keys; with a window of levels.
SlideSearch ownSearch(const std::filesystem::path& work) { return nestedIn(work, 6); }

SlideSearch ownRanked(const std::filesystem::path& work) {
  SlideSearch s = nestedIn(work, 6);
  s.ranked = true;
  return s;
}

SlideSearch ownWindowed(const std::filesystem::path& work) {
  SlideSearch s = ownRanked(work);
  s.window = kSlideEfficiencyWindow;
  return s;
}

// The board's own search with a window of levels made from the saved one:
// its levels linked, or with `copied` copied, or with `ranked` written
// again in ranked keys.
SearchIn windowFromOwn(bool copied, bool ranked) {
  return [copied, ranked](const std::filesystem::path& work) {
    SlideSearch s = nestedIn(work, 6);
    s.window = 3;
    s.windowFromSaved = true;
    s.copySavedLevels = copied;
    s.ranked = ranked;
    return s;
  };
}

// Every switch that makes another search of a saved one.
std::vector<SwitchCase> switchCases() {
  return {
      {"to the relaxed puzzle's search, from the board's own", ownSearch, relaxedFromSaved},
      {"to a window of levels, linked", ownSearch, windowFromOwn(false, false)},
      {"to a window of levels, copied", ownSearch, windowFromOwn(true, false)},
      {"to a window of levels in ranked keys, written again", ownSearch,
       windowFromOwn(false, true)},
      {"to the relaxed puzzle's search, from the board's own in ranked keys", ownRanked,
       relaxedFromSaved},
      {"to the relaxed puzzle's search, from the board's own with a window of levels",
       ownWindowed,
       [](const std::filesystem::path& work) {
         SlideSearch s = relaxedFromSaved(work);
         s.relaxedFromWindow = true;
         return s;
       }},
  };
}

// A saved search a pause cut short inside the move from kSwitchMove moves
// deep: its folder, the sidecar the pause left, the runs it names and their
// bytes with the sidecar's, the names of the state's files, and the levels.
struct PausedSearch {
  std::filesystem::path folder;
  SavedParts side;
  std::vector<std::filesystem::path> runs;
  std::uint64_t keptBytes = 0;
  std::set<std::string> ofState;
  unsigned int keyWidth = 0;
  SavedSets was;
};

PausedSearch pausedIn(const GridBoard& g, const SearchIn& saved, const std::filesystem::path& dir) {
  SlideSearch s = saved(dir);
  s.stopAtGrab = {.on = true, .move = kSwitchMove, .end = -1, .pass = 0, .grabs = 1};
  REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  REQUIRE(s.grabStopped.has_value());
  REQUIRE(s.depth == kSwitchMove);
  REQUIRE(s.blocksKept.has_value());
  REQUIRE(s.blocksKept->saved);
  PausedSearch p;
  p.folder = dir / searchName(g.puz, g.pr(), *g.start, s).folder;
  REQUIRE(readSavedParts(p.folder, p.side));
  REQUIRE(p.side.blocks.has_value());
  REQUIRE(p.side.blocks->keys > 0);
  REQUIRE(p.side.blocks->keys < p.side.curKeys);
  p.runs = runsOf(p.folder, p.side);
  REQUIRE_FALSE(p.runs.empty());
  p.keptBytes = std::filesystem::file_size(p.folder / kSidecar);
  for (const std::filesystem::path& run : p.runs) {
    p.keptBytes += std::filesystem::file_size(run);
  }
  p.ofState = stateNames(p.folder);
  p.keyWidth = s.keyWidth;
  p.was = savedSets(p.folder, s.keyWidth);
  return p;
}

// Whether the sidecar and every run of `p` are in `names`, or none of them
// (checked: nothing in between).
bool keptIn(const PausedSearch& p, const std::set<std::string>& names) {
  std::size_t there = names.contains(kSidecar) ? 1 : 0;
  for (const std::filesystem::path& run : p.runs) {
    there += names.contains(run.filename().string()) ? 1 : 0;
  }
  CHECK((there == 0 || there == p.runs.size() + 1));
  return there != 0;
}

// What a search run to its end came to.
struct SearchEnd {
  bool found = false;
  unsigned int moves = 0;
  std::vector<int> places;
  std::uint64_t visited = 0;
  std::uint64_t oneWayRepeats = 0;
  std::vector<std::string> levels;
};

void checkSame(const SearchEnd& a, const SearchEnd& b) {
  CHECK(a.found == b.found);
  CHECK(a.moves == b.moves);
  CHECK(a.places == b.places);
  CHECK(a.visited == b.visited);
  CHECK(a.oneWayRepeats == b.oneWayRepeats);
  CHECK(a.levels == b.levels);
}

// `s` run to its end on `g`; with `look`, called once as the run takes its
// first grab of a level's blocks.
SearchEnd runToEnd(const GridBoard& g, SlideSearch& s, const std::function<void()>& look = {}) {
  LevelSizes levels;
  levels.watch(s);
  std::atomic<bool> looked{false};
  if (look) {
    s.onGrab = [&](std::size_t, std::size_t) {
      if (!looked.exchange(true)) {
        look();
      }
    };
  }
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
  s.onGrab = nullptr;
  s.onLevel = nullptr;
  INFO(s.error);
  CHECK(looked.load() == static_cast<bool>(look));
  SearchEnd e;
  e.found = path.has_value();
  REQUIRE(e.found);
  CHECK(s.outcome == SlideOutcome::Found);
  e.moves = path->getMoves();
  e.places = placesAlong(*path);
  e.visited = s.visited;
  e.oneWayRepeats = s.oneWayRepeats;
  e.levels = levels.lines;
  return e;
}

// The saved search of `p`, which a pause cut short, carried on as itself
// in `dir`: it goes on from what the pause kept, to what the same search
// never stopped comes to.
void checkGoesOn(const GridBoard& g, const SearchIn& saved, const PausedSearch& p,
                 const std::filesystem::path& dir) {
  INFO("the saved search carried on as itself");
  SavedParts now;
  REQUIRE(readSavedParts(p.folder, now));
  CHECK((now == p.side));
  CHECK(namesIn(p.folder).size() == p.ofState.size() + 1 + p.runs.size());
  CHECK_THAT(unnamedFiles(p.folder), Catch::Matchers::IsEmpty());
  CHECK((savedSets(p.folder, p.keyWidth) == p.was));
  SlideSearch on = saved(dir);
  const SearchEnd carried = runToEnd(g, on);
  CHECK(on.resumed);
  CHECK(on.convertedFrom.empty());
  CHECK(on.blocksTakenUp == p.side.blocks->done);
  CHECK(on.keysTakenUp == p.side.blocks->keys);
  CHECK(on.keysTakenUp + on.takenUpRest == p.side.curKeys);
  SlideSearch whole = saved(dir.parent_path() / "whole");
  // (the levels a run tells are its own: those from the pause on)
  SearchEnd never = runToEnd(g, whole);
  REQUIRE(never.levels.size() >= carried.levels.size());
  never.levels.erase(never.levels.begin(),
                     never.levels.end() - static_cast<std::ptrdiff_t>(carried.levels.size()));
  checkSame(carried, never);
}

// The switch `c` made at Continue of the saved search paused inside a move,
// and of the same search stopped before that move: what the pause kept (the
// sidecar and its runs) is gone as the search made takes its first grab of
// blocks, the saved search's state and levels there as they were, and the
// search made comes to what it comes to from the search stopped between two
// moves (its path, its levels, its count): the move is made again. With
// `keeps` the saved search is to be kept (SlideSettings::keepSaved): then
// what the pause kept stays beside it, as it was, the search made is the
// same, and the saved search carried on as itself goes on from it.
void checkSwitch(const GridBoard& g, const SwitchCase& c, bool keeps) {
  INFO("a switch " << c.what << (keeps ? ", the saved search kept" : ""));
  const ScratchDir scratch("slidekeepswitch");
  const std::filesystem::path dir = scratch.path() / "paused";
  const std::filesystem::path ref = scratch.path() / "between";
  const PausedSearch p = pausedIn(g, c.saved, dir);
  {
    SlideSearch between = c.saved(ref);
    between.maxDepth = kSwitchMove;
    REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, between).has_value());
    REQUIRE(between.outcome == SlideOutcome::Stopped);
    REQUIRE(between.depth == kSwitchMove);
  }
  std::set<std::string> found;
  SlideSearch made = c.switched(dir);
  made.keepSaved = keeps;
  const SearchEnd fromPaused = runToEnd(g, made, [&] { found = namesIn(p.folder); });
  CHECK(made.resumed);
  CHECK(made.convertedFrom == p.folder.string());
  SlideSearch other = c.switched(ref);
  other.keepSaved = keeps;
  const SearchEnd fromBetween = runToEnd(g, other);
  CHECK_FALSE(other.convertedFrom.empty());
  checkSame(fromPaused, fromBetween);
  // as the search made began to expand
  CHECK(keptIn(p, found) == keeps);
  CHECK(std::ranges::includes(found, p.ofState));
  CHECK(found.size() == p.ofState.size() + (keeps ? 1 + p.runs.size() : 0));
  if (keeps) {
    checkGoesOn(g, c.saved, p, dir);
  } else {
    CHECK_FALSE(std::filesystem::exists(p.folder));
  }
}

}  // namespace

// A switch at Continue that makes another search of the saved one drops
// what a pause kept of the move it cut short (D.5): the sidecar and its
// runs are no part of what the switch reads, and the search made makes the
// move again, to the same levels, count and path as from the saved search
// stopped before the move. Every switch: to the relaxed puzzle's search
// (Continue as Relaxed), whose levels are written again in its keys; to a
// window of levels (the saved levels linked, copied, or written again in
// ranked keys); to the relaxed puzzle's search from the board's own in
// ranked keys (written again in one pass) and from the board's own with a
// window of levels (the later relaxed switch, whose saved search has a
// window and a sidecar of its own). (The quick case of a switch is the one
// to a window above.)
TEST_CASE("sliding: a switch at Continue drops what a pause kept of a move and makes the move "
          "again",
          "[sliding][resume][keepwork][window][relaxed][carry][cells][parallel][slow]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  for (const SwitchCase& c : switchCases()) {
    checkSwitch(wide, c, false);
  }
}

// A switch asked to keep the saved search (SlideSettings::keepSaved) leaves
// what the pause kept beside it: the saved search is as the pause left it,
// sidecar and runs, and carried on as itself it goes on from the
// arrangement the pause left its move at, to what the same search never
// stopped comes to. The search the switch made is the same either way.
TEST_CASE("sliding: a switch that keeps the saved search keeps what a pause kept of its move",
          "[sliding][resume][keepwork][window][relaxed][carry][cells][parallel][slow]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  const std::vector<SwitchCase> cases = switchCases();
  for (const std::size_t k : {0U, 1U, 5U}) {
    checkSwitch(wide, cases.at(k), true);
  }
}

// A switch that is refused for want of room changes nothing: the room it
// asks for is reckoned before what the pause kept is dropped (and counts
// it as freed), so the saved search still has the work of its move, and
// goes on from it when it is carried on as itself.
TEST_CASE("sliding: a switch refused for room leaves what a pause kept of the move",
          "[sliding][resume][keepwork][relaxed][carry][cells][parallel]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  const ScratchDir scratch("slidekeeprefused");
  const std::filesystem::path dir = scratch.path() / "paused";
  const PausedSearch p = pausedIn(wide, ownSearch, dir);
  SlideSearch refused = relaxedFromSaved(dir);
  refused.diskBudget = 1;
  CHECK_FALSE(findSlidePath(wide.puz, wide.pr(), *wide.start, refused).has_value());
  INFO(refused.error);
  CHECK(refused.fromSavedRefused);
  CHECK(refused.convertedFrom.empty());
  CHECK(refused.error.find("could not be carried on") != std::string::npos);
  CHECK(keptIn(p, namesIn(p.folder)));
  checkGoesOn(wide, ownSearch, p, dir);
}

namespace {

// Free Disk and Continue's search of the relaxed puzzle from the saved
// search in `work`, on a small disk of `disk` bytes (0: the disk's own)
// that holds the work folder's files (SlideSettings::pretendDiskBytes).
SlideSearch freeDiskFrom(const std::filesystem::path& work, std::uint64_t disk) {
  SlideSearch s = relaxedFromSaved(work);
  s.freeDisk = disk != 0;
  s.pretendDiskBytes = disk;
  s.diskReserve = 0;
  return s;
}

// What Free Disk and Continue would do in `work` on a disk of `disk` bytes
// (slideCarryPlan: nothing changed).
SlideFreeDisk freeDiskAdvice(const GridBoard& g, const std::filesystem::path& work,
                             std::uint64_t disk) {
  const SlideCarryPlan plan = slideCarryPlan(g.puz, g.pr(), *g.start, freeDiskFrom(work, disk));
  INFO(plan.why);
  REQUIRE(plan.carryOn != SlideCarryOn::None);
  REQUIRE(plan.freeDisk.has_value());
  return *plan.freeDisk;
}

// Whether the switch in `work` goes on on a disk of `disk` bytes, with
// `beside` without a cut.
bool fitsOn(const GridBoard& g, const std::filesystem::path& work, std::uint64_t disk,
            bool beside) {
  const SlideFreeDisk f = freeDiskAdvice(g, work, disk);
  return f.helps && !(beside && f.cuts);
}

// The smallest disk the switch in `work` goes on on, with `beside` without
// a cut. Reckoned from what is told of a disk of `from` bytes (one with
// room beside, or for the cut one a byte short of that): on the small disk
// the room is the disk less what the work folder holds, so the smallest is
// what the switch needs over that; then checked, and searched for where
// the reckoning does not hold (each look is a carry plan made).
std::uint64_t leastDisk(const GridBoard& g, const std::filesystem::path& work, bool beside,
                        std::uint64_t from) {
  const SlideFreeDisk at = freeDiskAdvice(g, work, from);
  if (at.helps && at.cuts != beside && from >= at.roomBytes) {
    const std::uint64_t guess = at.needBytes + (from - at.roomBytes);
    if (guess > 1 && fitsOn(g, work, guess, beside) && !fitsOn(g, work, guess - 1, beside)) {
      return guess;
    }
  }
  std::uint64_t hi = std::uint64_t{1} << 16;
  while (!fitsOn(g, work, hi, beside)) {
    hi *= 2;
    REQUIRE(hi < (std::uint64_t{1} << 40));
  }
  std::uint64_t lo = 1;
  while (lo < hi) {
    const std::uint64_t mid = lo + ((hi - lo) / 2);
    if (fitsOn(g, work, mid, beside)) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  return hi;
}

}  // namespace

// Free Disk and Continue and what a pause kept of a move. The switch drops
// the sidecar and its runs before it writes, whether it cuts the saved
// search or not, so its room check counts their bytes as freed: the
// smallest disk it has room on beside the saved search, and the smallest it
// goes on on with the cut, are those of the same folder without them (and
// what the cut is told to free is more by their bytes). On the smallest
// disk with room beside, the switch is made without a cut, the sidecar and
// its runs gone and the saved search's files as they were; on the smallest
// with the cut, the cut deletes them with the files the switch never
// reads. Either search, carried on, comes to what it comes to from the
// folder without them.
TEST_CASE("sliding: Free Disk and Continue counts what a pause kept of a move as freed, and its "
          "cut deletes it",
          "[sliding][resume][keepwork][window][relaxed][carry][cells][parallel][slow]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  const ScratchDir scratch("slidekeepfreedisk");
  const std::filesystem::path dir = scratch.path() / "paused";
  const PausedSearch p = pausedIn(wide, ownSearch, dir);
  // the same folder without what the pause kept: the search stopped before
  // the move
  const auto [bare, bareFolder] = copyOfWork(dir, p.folder, "bare");
  std::filesystem::remove(bareFolder / kSidecar);
  for (const std::filesystem::path& run : p.runs) {
    std::filesystem::remove(bareFolder / run.filename());
  }
  REQUIRE(namesIn(bareFolder) == p.ofState);
  const std::uint64_t beside = leastDisk(wide, dir, true, std::uint64_t{1} << 30);
  const std::uint64_t cut = leastDisk(wide, dir, false, beside - 1);
  INFO("room beside from a disk of " << beside << " bytes, with the cut from " << cut
                                     << "; the pause kept " << p.keptBytes << " bytes");
  CHECK(cut < beside);
  // (the folder without them: the same two disks, to the byte)
  CHECK(fitsOn(wide, bare, beside, true));
  CHECK_FALSE(fitsOn(wide, bare, beside - 1, true));
  CHECK_FALSE(fitsOn(wide, bare, cut - 1, false));
  const SlideFreeDisk withCut = freeDiskAdvice(wide, dir, cut);
  const SlideFreeDisk bareCut = freeDiskAdvice(wide, bare, cut);
  CHECK(withCut.helps);
  CHECK(withCut.cuts);
  CHECK(bareCut.helps);
  CHECK(bareCut.cuts);
  CHECK(withCut.freesBytes == bareCut.freesBytes + p.keptBytes);
  CHECK(withCut.needBytes == bareCut.needBytes);
  CHECK(withCut.roomBytes == bareCut.roomBytes);

  // The switch itself on a disk of `disk` bytes in a copy of `from`,
  // stopped as soon as it is made; then the search made carried on, with
  // the disk its own, to its end.
  struct Freed {
    bool cut = false;
    std::uint64_t freedBytes = 0;
    std::set<std::string> left;
    SearchEnd end;
  };
  const auto freed = [&](const std::filesystem::path& from, std::uint64_t disk,
                         const std::string& name) {
    INFO(name << ": a disk of " << disk << " bytes");
    const auto [work, folder] = copyOfWork(from, p.folder, name);
    SlideSearch s = freeDiskFrom(work, disk);
    s.maxDepth = kSwitchMove;
    CHECK_FALSE(findSlidePath(wide.puz, wide.pr(), *wide.start, s).has_value());
    INFO(s.error);
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(s.saved);
    CHECK_FALSE(s.fromSavedRefused);
    CHECK(s.convertedFrom == folder.string());
    Freed f;
    f.cut = !s.cutFrom.empty();
    f.freedBytes = s.cutFreedBytes;
    REQUIRE(std::filesystem::exists(folder));
    f.left = namesIn(folder);
    SlideSearch on = freeDiskFrom(work, 0);
    f.end = runToEnd(wide, on);
    CHECK(on.resumed);
    CHECK_FALSE(std::filesystem::exists(folder));
    return f;
  };
  const Freed roomy = freed(dir, beside, "roomy");
  CHECK_FALSE(roomy.cut);
  CHECK_FALSE(keptIn(p, roomy.left));
  CHECK(roomy.left == p.ofState);
  const Freed roomyBare = freed(bare, beside, "roomy-bare");
  CHECK_FALSE(roomyBare.cut);
  checkSame(roomy.end, roomyBare.end);
  const Freed tight = freed(dir, cut, "tight");
  CHECK(tight.cut);
  CHECK_FALSE(keptIn(p, tight.left));
  CHECK(tight.left.size() < p.ofState.size());
  CHECK(std::ranges::includes(p.ofState, tight.left));
  const Freed tightBare = freed(bare, cut, "tight-bare");
  CHECK(tightBare.cut);
  CHECK(tight.left == tightBare.left);
  CHECK(tight.freedBytes == tightBare.freedBytes + p.keptBytes);
  checkSame(tight.end, tightBare.end);
  checkSame(tight.end, roomy.end);
}

// A search carried on with other options than the run that was paused goes
// on from what the pause kept wherever the options name the same search
// (D.5): what was kept is of the level and of the search's keys, whatever
// the run that goes on does with its memory, its files or its passes.
//  - Another number of parts (--slide-parts): the cuts the passes were made
//    at are the move's, kept with the passes done, and the level is the
//    same whatever its passes, so the move goes on in the passes it was
//    begun in; a level begun at once stays in one pass.
//  - Other storage: every level a file where they were in memory, and the
//    other way round; an offload folder for the old levels; another
//    compression (a set is read whatever it was written with).
//  - Asked to go from the start alone: a saved search with a goal end is
//    carried on with it.
// The harness checks each as any stop: the blocks and the passes the
// sidecar names taken up, nothing expanded twice, the levels, the count and
// the path those of the search never stopped.
TEST_CASE("sliding: a search carried on with other options goes on from what a pause kept",
          "[sliding][resume][keepwork][parts][parallel][slow]") {
  const GridBoard small = settledHeartBoard(284);
  struct Other {
    std::string what;
    TakeUpKind kind;
    SlideGrabStop at;
    std::function<void(SlideSearch&)> change;
  };
  const std::vector<Other> others = {
      {"three parts, carried on with the parts the disk asks for", inParts(small, 3), kInPassOne,
       [](SlideSearch& s) { s.parts = 0; }},
      {"three parts, carried on with five", inParts(small, 3), kInPassOne,
       [](SlideSearch& s) { s.parts = 5; }},
      {"at once, carried on in three parts", bothEnds(small), kInFirstPass,
       [](SlideSearch& s) { s.parts = 3; }},
      {"in memory, carried on with every level a file and an offload folder", bothEnds(small),
       kInFirstPass,
       [](SlideSearch& s) {
         s.memoryLevelBytes = 1;
         s.autosaveFloorSeconds = 0;
         s.autosaveEveryLevel = true;
         const std::filesystem::path off = std::filesystem::path(s.workDir).parent_path() / "off";
         std::filesystem::create_directories(off);
         s.offload.dir = off.string();
         s.offload.sameDiskOk = true;
         s.offload.pace = OffloadPace::EachLevel;
       }},
      {"every level a file, carried on in memory", everyLevelAFile(small), kInFirstPass,
       [](SlideSearch& s) {
         s.memoryLevelBytes = SlideSearch().memoryLevelBytes;
         s.autosaveEveryLevel = false;
       }},
      {"carried on with files written as they are", bothEnds(small), kInFirstPass,
       [](SlideSearch& s) { s.compression = 0; }},
      {"written as they are, carried on compressed", everyLevelAFile(small), kInFirstPass,
       [](SlideSearch& s) { s.compression = 19; }},
      {"carried on asked to go from the start alone", bothEnds(small), kInFirstPass,
       [](SlideSearch& s) { s.oneEnd = true; }},
  };
  for (const Other& o : others) {
    INFO(o.what);
    TakeUpKind kind = o.kind;
    if (o.what.starts_with("written as they are")) {
      const auto make = kind.make;
      kind.make = [make](const std::filesystem::path& w) {
        SlideSearch s = make(w);
        s.compression = 0;
        return s;
      };
    }
    KeepWorkHarness h(kind);
    KeepWorkRun run;
    run.carryArm = o.change;
    const KeepWorkResult r = h.stopAndCarryOn(o.at, run);
    CHECK(r.stopped);
    REQUIRE(r.sidecar.has_value());
    CHECK(r.blocksTakenUp == r.sidecar->blocks->done);
    CHECK(r.partsTakenUp == r.sidecar->nextPass);
    CHECK(r.keysTakenUp > 0);
  }
}

// Options that name another search (the width of its keys, here) never
// reach what the pause kept: the run begins its own search in a folder of
// its own, and the paused search is left as it was, sidecar and runs, to
// go on from them when it is carried on as itself. A sidecar that says it
// is in keys of another width is another search's, and dropped.
TEST_CASE("sliding: a search in other keys leaves what a pause kept to the search it is of",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  const ScratchDir scratch("slidekeepotherkeys");
  const std::filesystem::path dir = scratch.path() / "work";
  KeepWorkResult r;
  const std::filesystem::path folder = h.stopIn(dir, kInFirstPass, r);
  REQUIRE(r.stopped);
  REQUIRE(r.sidecar.has_value());
  const SavedParts side = *r.sidecar;
  const std::set<std::string> names = namesIn(folder);
  {
    SlideSearch wider = h.kind().make(dir);
    wider.minKeyBits = 128;
    wider.maxDepth = 3;
    CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, wider).has_value());
    CHECK(wider.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(wider.resumed);
    CHECK(wider.keyWidth == 128);
    CHECK(wider.blocksTakenUp == 0);
    const std::filesystem::path own =
        dir / searchName(small.puz, small.pr(), *small.start, wider).folder;
    REQUIRE(own != folder);
    REQUIRE(std::filesystem::exists(own));
    std::filesystem::remove_all(own);
  }
  CHECK(namesIn(folder) == names);
  SavedParts now;
  REQUIRE(readSavedParts(folder, now));
  CHECK((now == side));
  const std::vector<std::string> log = h.carryOnIn(dir, r);
  KeepWorkHarness::checkTakenUp(r, side);
  CHECK(r.blocksTakenUp == side.blocks->done);
  checkSpoilt(h, kInFirstPass,
              {"in keys of another width",
               rewritten([](SavedParts& p) {
                 const std::size_t words = p.keyWords;
                 for (std::vector<std::uint64_t>* keys : {&p.met, &p.cuts, &p.blocks->next}) {
                   std::vector<std::uint64_t> wider;
                   for (std::size_t at = 0; at < keys->size(); at += words) {
                     wider.insert(wider.end(), keys->begin() + static_cast<std::ptrdiff_t>(at),
                                  keys->begin() + static_cast<std::ptrdiff_t>(at + words));
                     wider.push_back(0);
                   }
                   *keys = std::move(wider);
                 }
                 p.keyWords++;
               }),
               "it is another search's"});
}

// A level file that is not the one the sidecar was written beside (D.5):
// the same arrangements written again in other bytes. What the pause kept
// is of the file as it was, so it is dropped, and the move made again.
TEST_CASE("sliding: what a pause kept is dropped where the level's file is not the same",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  REQUIRE(h.keyWidth() == 64);
  checkSpoilt(h, kInFirstPass,
              {"beside a level file written again in other bytes",
               [](const std::filesystem::path& folder, const SavedParts& p) {
                 std::vector<std::uint64_t> keys;
                 {
                   levels::KeySet<std::uint64_t> set;
                   REQUIRE(set.open(folder / p.cur));
                   REQUIRE(set.load(keys));
                   set.keepFile();
                 }
                 REQUIRE(keys.size() == p.curKeys);
                 levels::KeySet<std::uint64_t> again;
                 REQUIRE(again.create(folder / p.cur,
                                      levels::FileOptions{0, levels::kChunkBytes, nullptr}));
                 REQUIRE(again.addAll(keys.begin(), keys.end()));
                 REQUIRE(again.finish());
                 again.keepFile();
                 REQUIRE(std::filesystem::file_size(folder / p.cur) != p.curBytes);
               },
               kNotOfLevel});
}

#ifdef __SIZEOF_INT128__
// A saved search with files an earlier version wrote, which are written
// again before the search goes on (convertOlder), takes nothing up (D.5):
// here one of its older levels is such a file (a search carried on by this
// version while its disk had no room to write them all again, then paused
// inside a move). The sidecar and its runs are dropped, the file is written
// again, and the move is made again, to the levels of the search never
// stopped.
TEST_CASE("sliding: what a pause kept is dropped where an earlier version's files are written "
          "again",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(bothEnds(small));
  REQUIRE(h.keyWidth() == 64);
  checkSpoilt(h, kInFirstPass,
              {"beside a level file of an earlier version",
               [](const std::filesystem::path& folder, const SavedParts& p) {
                 // (a file of the state's that is not the level expanded)
                 std::string older;
                 for (const std::string& name : stateNames(folder)) {
                   if (name != "state.bin" && name != p.cur) {
                     older = name;
                   }
                 }
                 REQUIRE_FALSE(older.empty());
                 std::vector<std::uint64_t> keys;
                 {
                   levels::KeySet<std::uint64_t> set;
                   REQUIRE(set.open(folder / older));
                   REQUIRE(set.load(keys));
                   set.keepFile();
                 }
                 writeOlderSet(folder / older, keys);
               },
               "the saved search's files are an earlier version's, written again first"});
}
#endif

// An end's first level after a carry is never made from passes kept (D.5,
// "a carry's cut"): its merges look every arrangement up in the wall, which
// is let go of as the level is made, so a pause in a later pass of it keeps
// nothing (the case above), and a sidecar that says a pass of it was done is
// refused whatever else it holds. Here the sidecar of a pause in that
// level's first pass, rewritten as one of its second pass of two.
TEST_CASE("sliding: a sidecar that says a pass was done of an end's first level after a carry is "
          "dropped",
          "[sliding][resume][keepwork][window][relaxed][carry][cells][parts][parallel][slow]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  KeepWorkHarness h(relaxedCarry(wide, 16));
  checkSpoilt(h, {.on = true, .move = 16, .end = -1, .pass = 0, .grabs = 1},
              {"of the second pass of two",
               rewritten([](SavedParts& p) {
                 p.passes = 2;
                 p.nextPass = 1;
                 p.cuts = p.blocks->next;
                 p.passSizes = {0};
                 p.counted = p.curKeys;
               }),
               kNotOfLevel});
}

// A pause that comes as the last blocks of a pass are expanded, in a pass
// that is not the level's last (a level made in parts: the next pass would
// hear the pause), halts the pass with every block done. What is kept is
// the whole pass, with no arrangement to go on from, and the run that
// carries the search on expands nothing of it: its merges take the runs
// kept, the level that waited for the visited sets goes in beside them,
// and the level goes on with the next pass, to the levels of the search
// never stopped. Of the first pass and of a later one.
TEST_CASE("sliding: a pause as a pass's last blocks are expanded keeps the whole pass",
          "[sliding][resume][keepwork][parts][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  KeepWorkHarness h(inParts(small, 3));
  for (const unsigned int pass : {0U, 1U}) {
    INFO("pass " << pass);
    const ScratchDir scratch("slidekeepwholepass");
    const std::filesystem::path dir = scratch.path() / "work";
    const StopSource stop;
    SlideSearch s = h.kind().make(dir);
    s.stop = stop.token();
    s.proveBlocksKept = true;
    std::atomic<std::uint64_t> depth{0};
    std::atomic<unsigned int> passAt{0};
    s.onDepth = [&](std::uint64_t d) { depth.store(d); };
    s.onPart = [&](unsigned int p, unsigned int) { passAt.store(p); };
    s.onGrab = [&](std::size_t end, std::size_t blocks) {
      if (depth.load() == 16 && passAt.load() == pass && end == blocks) {
        stop.request(StopKind::Pause);
      }
    };
    REQUIRE_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
    s.onDepth = nullptr;
    s.onPart = nullptr;
    s.onGrab = nullptr;
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(s.depth == 16);
    CHECK(s.levelCut);
    REQUIRE(s.blocksKept.has_value());
    CHECK(s.blocksKept->saved);
    CHECK(s.blocksKept->blocks == s.blocksKept->ofBlocks);
    CHECK(s.blocksKept->next.empty());
    REQUIRE(s.blocksProof.has_value());
    CHECK(s.blocksProof->checked);
    CHECK(s.blocksProof->wholeChecked);
    CHECK_THAT(s.blocksProof->wrong, Catch::Matchers::IsEmpty());
    const std::filesystem::path folder =
        dir / searchName(small.puz, small.pr(), *small.start, s).folder;
    SavedParts side;
    REQUIRE(readSavedParts(folder, side));
    REQUIRE(side.blocks.has_value());
    CHECK(side.nextPass == pass);
    CHECK(side.blocks->next.empty());
    CHECK(side.blocks->keys == side.curKeys);
    CHECK(side.blocks->done == side.blocks->of);
    CHECK(side.counted == side.curKeys);
    REQUIRE_FALSE(runsOf(folder, side).empty());
    CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
    KeepWorkResult r;
    r.at = {.on = true, .move = 16, .end = -1, .pass = pass, .grabs = 0};
    r.stopped = true;
    r.sidecar = side;
    const std::vector<std::string> log = h.carryOnIn(dir, r);
    KeepWorkHarness::checkTakenUp(r, side);
    CHECK(r.keysTakenUp == side.curKeys);
    CHECK(r.takenUpRest == 0);
    CHECK(r.carriedGrabs == 0);
    CHECK_FALSE(says(log, "is not taken up ("));
    CHECK(says(log, " goes on where the pause left its expansion: "));
  }
}

// D.6: the disk of the work a pause kept. The stop's save falls back to
// the search without that work where it cannot be written with it, and a
// write that fails in the move keeps none of it; a search carried on
// reckons the rest of the move's need before it goes on, and where the
// disk has not the room stops for the disk with the folder as it found
// it; and the work kept is told and dropped (halfBuiltIn, dropHalfBuilt).

namespace {

// The search of a run to its end in `dir` (`made` of it, carried on there)
// against the same search never stopped, run in `whole`: the levels the
// run told are its own, the last ones.
void checkSameAsNever(const GridBoard& g, const SearchEnd& carried, SlideSearch whole) {
  SearchEnd never = runToEnd(g, whole);
  REQUIRE(never.levels.size() >= carried.levels.size());
  never.levels.erase(never.levels.begin(),
                     never.levels.end() - static_cast<std::ptrdiff_t>(carried.levels.size()));
  checkSame(carried, never);
}

// A search saved inside a move, as the search stopped between the moves
// before it (`between`) is saved: its levels and count (the visited sets
// may hold the level that waited, merged beside the move).
void checkAsBetween(const SavedSets& saved, const SavedSets& between) {
  CHECK(saved.depth == between.depth);
  CHECK(saved.levels == between.levels);
  CHECK(saved.visited == between.visited);
  CHECK(saved.oneWayRepeats == between.oneWayRepeats);
}

// The files of a folder and what each holds, byte for byte.
std::map<std::string, std::string> filesOf(const std::filesystem::path& folder) {
  std::map<std::string, std::string> files;
  for (const auto& e : std::filesystem::directory_iterator(folder)) {
    std::ifstream in(e.path(), std::ios::binary);
    std::ostringstream bytes;
    bytes << in.rdbuf();
    files[e.path().filename().string()] = bytes.str();
  }
  return files;
}

// The search on the wide board with a reserve of nothing, so that the
// room's sums are the disk's own (SlideSearch::pretendDiskBytes counts
// the search's files).
SlideSearch ownSearchNoReserve(const std::filesystem::path& work) {
  SlideSearch s = ownSearch(work);
  s.diskReserve = 0;
  return s;
}

// The room of the move `p` cut short as a search carried on takes it up
// (SlideSearch::halfBuiltRoom), on the disk as it is: in a copy of the
// work folder `dir`, the search paused before it begins.
SlideHalfBuiltRoom roomOf(const GridBoard& g, const PausedSearch& p,
                          const std::filesystem::path& dir) {
  const auto [work, folder] = copyOfWork(dir, p.folder, "probe");
  SlideSearch s = ownSearchNoReserve(work);
  const StopSource stop;
  stop.request(StopKind::Pause);
  s.stop = stop.token();
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK_FALSE(s.diskStop.has_value());
  REQUIRE(s.halfBuiltRoom.has_value());
  return *s.halfBuiltRoom;
}

// A search carried on that stops for the disk before the move `p` cut
// short goes on: saved, nothing searched or written, the folder as it was
// found, the stop's room that of `room`. Its stop is given.
SlideDiskStop stoppedBefore(const GridBoard& g, SlideSearch& s, const PausedSearch& p,
                            const SlideHalfBuiltRoom& room) {
  const std::map<std::string, std::string> was = filesOf(p.folder);
  std::mutex logMutex;
  std::vector<std::string> log;
  s.onLog = [&](LogLevel, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.push_back(line);
  };
  std::atomic<unsigned int> grabs{0};
  s.onGrab = [&](std::size_t, std::size_t) { grabs.fetch_add(1); };
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  INFO(s.error);
  CHECK(s.outcome == SlideOutcome::Disk);
  CHECK(s.saved);
  CHECK_FALSE(s.resumed);
  CHECK(s.depth == kSwitchMove);
  CHECK(grabs.load() == 0);
  CHECK(s.blocksTakenUp == 0);
  CHECK(s.error.find("move " + std::to_string(kSwitchMove + 1)) != std::string::npos);
  CHECK(says(log, "with the work of move " + std::to_string(kSwitchMove + 1) + " so far"));
  CHECK(says(log, "The search is saved in "));
  // (what was taken up is told only by a move that goes on from it)
  CHECK_FALSE(says(log, " goes on where the pause left its expansion: "));
  CHECK_FALSE(says(log, "Carried on the saved search in "));
  CHECK((filesOf(p.folder) == was));
  REQUIRE(s.halfBuiltRoom.has_value());
  REQUIRE(s.diskStop.has_value());
  const SlideDiskStop d = *s.diskStop;
  REQUIRE(d.halfBuilt.has_value());
  CHECK(d.halfBuilt->folder == p.folder.string());
  CHECK(d.halfBuilt->move == kSwitchMove + 1);
  const SlideHalfBuiltRoom& taken = *s.halfBuiltRoom;
  for (const SlideHalfBuiltRoom* r : {&d.halfBuilt->room, &taken}) {
    CHECK(r->keptBytes == room.keptBytes);
    CHECK(r->usedBytes == room.usedBytes);
    CHECK(r->memoryBytes == room.memoryBytes);
    CHECK(r->restBytes == room.restBytes);
  }
  CHECK_FALSE(d.halfBuilt->fit.fits);
  CHECK(d.needBytes == d.halfBuilt->fit.needBytes);
  CHECK(d.freeBytes == d.halfBuilt->fit.freeBytes);
  CHECK(d.byLimit == d.halfBuilt->fit.byLimit);
  return d;
}

}  // namespace

// The stop's save first tries with the work a pause kept (the runs of the
// pass it halted, named by the sidecar), and where the state cannot be
// written with it (here a folder in the way of the state's temporary file,
// taken away once the save has given up), writes it without: the search
// saved as a stop that kept nothing saves it, the runs gone, and the next
// run makes the move again, to the end the search never paused comes to.
// The stop told the work as kept while that save wrote: a Warning says it
// is not, and the stop no longer tells the move (SlideStopProgress::move).
TEST_CASE("sliding: a pause's save that cannot be written with the work kept is written without it",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  const ScratchDir scratch("slidekeepsavewithout");
  const std::filesystem::path dir = scratch.path() / "work";
  SlideSearch s = nestedIn(dir, 0);
  s.stopAtGrab = kInFirstPass;
  s.maxDepth = static_cast<unsigned int>(kInFirstPass.move + 1);
  SlideStopProgress told;
  s.stopProgress = &told;
  const std::filesystem::path folder = dir / searchName(small.puz, small.pr(), *small.start, s).folder;
  const std::filesystem::path blocker = folder / "state.bin.tmp";
  std::vector<SlideKeptStep> steps;
  std::uint64_t toldMove = 0;
  s.onKeptSave = [&](SlideKeptStep step) {
    steps.push_back(step);
    if (step == SlideKeptStep::Filed) {
      toldMove = told.move.load();
      std::filesystem::create_directories(blocker);
    } else if (step == SlideKeptStep::Unsaved) {
      std::filesystem::remove(blocker);
    }
  };
  std::mutex logMutex;
  LeveledLog log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.emplace_back(level, line);
  };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  REQUIRE(s.grabStopped.has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK(s.saved);
  CHECK(s.savedAsStopped);
  CHECK(s.depth == kInFirstPass.move);
  CHECK((steps == std::vector<SlideKeptStep>{SlideKeptStep::Flushed, SlideKeptStep::Filed,
                                             SlideKeptStep::Unsaved}));
  CHECK(toldMove == kInFirstPass.move + 1);
  CHECK(told.move.load() == 0);
  checkUnkeptOnce(log, unkeptLine(kInFirstPass.move, "the search could not be saved with it"));
  CHECK_FALSE(s.blocksKept.has_value());
  CHECK_FALSE(std::filesystem::exists(blocker));
  CHECK_FALSE(std::filesystem::exists(folder / kSidecar));
  CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
  checkAsBetween(savedSets(folder, s.keyWidth), stoppedAt(bothEnds(small), kInFirstPass.move));
  SlideSearch on = nestedIn(dir, 0);
  const SearchEnd carried = runToEnd(small, on);
  CHECK(on.resumed);
  CHECK(on.blocksTakenUp == 0);
  CHECK(on.keysTakenUp == 0);
  checkSameAsNever(small, carried, nestedIn(scratch.path() / "whole", 0));
}

// Where the state cannot be written without that work either (the folder
// stays in the way), the search is not saved as it stopped, and it was
// never saved while it ran: the Warning says the work is not kept and
// leaves how the search stands to the line after it, an Error here; the
// stop no longer tells the move.
TEST_CASE("sliding: a pause's save that cannot be written with the work kept or without it says "
          "the work is not kept",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  const ScratchDir scratch("slidekeepsaveneither");
  const std::filesystem::path dir = scratch.path() / "work";
  SlideSearch s = nestedIn(dir, 0);
  s.stopAtGrab = kInFirstPass;
  s.maxDepth = static_cast<unsigned int>(kInFirstPass.move + 1);
  SlideStopProgress told;
  s.stopProgress = &told;
  const std::filesystem::path folder = dir / searchName(small.puz, small.pr(), *small.start, s).folder;
  std::vector<SlideKeptStep> steps;
  std::uint64_t toldMove = 0;
  s.onKeptSave = [&](SlideKeptStep step) {
    steps.push_back(step);
    if (step == SlideKeptStep::Filed) {
      toldMove = told.move.load();
      std::filesystem::create_directories(folder / "state.bin.tmp");
    }
  };
  std::mutex logMutex;
  LeveledLog log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.emplace_back(level, line);
  };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  REQUIRE(s.grabStopped.has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK_FALSE(s.saved);
  CHECK_FALSE(s.savedAsStopped);
  CHECK((steps == std::vector<SlideKeptStep>{SlideKeptStep::Flushed, SlideKeptStep::Filed,
                                             SlideKeptStep::Unsaved}));
  CHECK(toldMove == kInFirstPass.move + 1);
  CHECK(told.move.load() == 0);
  const std::lock_guard<std::mutex> lock(logMutex);
  checkUnkeptOnce(log, "The work of move " + std::to_string(kInFirstPass.move + 1) +
                           " could not be kept (the search could not be saved with it, nor "
                           "without it).");
  // (and after it, how the search stands)
  REQUIRE_FALSE(log.empty());
  CHECK(log.back().first == LogLevel::Error);
  CHECK(log.back().second.find("The search stopped, and could not be saved in " +
                               folder.string()) == 0);
  CHECK_FALSE(s.blocksKept.has_value());
  CHECK(s.partsKept == 0);
  CHECK_FALSE(std::filesystem::exists(folder / kSidecar));
}

// A write that fails in the move a search carried on goes on with (the
// disk full: writeFailed) keeps nothing of that move: the stop's save drops
// what the pause kept, sidecar and runs, and saves the search at the move
// before, and the next run makes the move again. The user was told that
// work is kept (the pause's lines, and the run's as it took it up): a
// Warning says it is gone.
TEST_CASE("sliding: a write that fails in a move carried on keeps no work of it",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  const TakeUpKind kind = everyLevelAFile(small);
  const ScratchDir scratch("slidekeepwritefails");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideGrabStop at{.on = true, .move = 16, .end = 1, .pass = 0, .grabs = 1};
  SlideSearch first = kind.make(dir);
  first.stopAtGrab = at;
  first.maxDepth = static_cast<unsigned int>(at.move + 1);
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, first).has_value());
  REQUIRE(first.grabStopped.has_value());
  REQUIRE(first.saved);
  const std::filesystem::path folder =
      dir / searchName(small.puz, small.pr(), *small.start, first).folder;
  SavedParts side;
  REQUIRE(readSavedParts(folder, side));
  const std::vector<std::filesystem::path> runs = runsOf(folder, side);
  REQUIRE_FALSE(runs.empty());

  SlideSearch s = kind.make(dir);
  s.maxDepth = static_cast<unsigned int>(at.move + 1);
  s.failWriteAt = 1;
  s.failWriteOnce = true;
  std::mutex logMutex;
  LeveledLog log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.emplace_back(level, line);
  };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  INFO(s.error);
  CHECK(s.outcome == SlideOutcome::Disk);
  CHECK(s.saved);
  CHECK(s.diskHeldToFree);
  CHECK(s.depth == at.move);
  {
    const std::lock_guard<std::mutex> lock(logMutex);
    CHECK(std::ranges::count(
              log, std::pair{LogLevel::Warning,
                             "The work a pause kept of move " + std::to_string(at.move + 1) +
                                 " is gone: the move went on from it and did not come to its "
                                 "end, and is made again from its start when the search is "
                                 "carried on."}) == 1);
    CHECK(std::ranges::count_if(log, [](const auto& line) {
            return line.second.find("The work a pause kept of move") != std::string::npos;
          }) == 1);
  }
  // (it had the room to go on: no stop for the disk before it)
  CHECK(s.halfBuiltRoom.has_value());
  CHECK_FALSE(s.diskStop.has_value());
  CHECK_FALSE(std::filesystem::exists(folder / kSidecar));
  for (const std::filesystem::path& run : runs) {
    INFO(run.string());
    CHECK_FALSE(std::filesystem::exists(run));
  }
  CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
  checkAsBetween(savedSets(folder, s.keyWidth), stoppedAt(kind, at.move));
  SlideSearch on = kind.make(dir);
  const SearchEnd carried = runToEnd(small, on);
  CHECK(on.resumed);
  CHECK(on.blocksTakenUp == 0);
  checkSameAsNever(small, carried, kind.make(scratch.path() / "whole"));
}

// A search carried on reckons again, before the move a pause cut short
// goes on, what the rest of that move needs on the disk (the whole move's
// need, as the disk check before it reckoned it, less the runs kept, which
// are on the disk already). Where the disk has not that room beside the
// reserve and what memory holds, the search stops for the disk before the
// move, nothing written: the folder is left as it was found, the work kept
// with it, and the stop says whether the move made again in more passes,
// the work dropped, would have the room (here parts are left to the disk:
// up to kSlideAutoParts). With parts asked for that are those the move was
// cut in, dropping never makes the room. Held by the disk the search may
// take (a budget lowered since the pause), the levels without the runs kept
// count, as they did before the move began: over it the search stops, and
// dropping does not help; within it the move goes on, its runs over it.
// halfBuiltFitNow reckons the room of the stop again with the settings and
// the disk as they are. Once the disk has the room, the next Continue goes
// on from the work kept, to what the search never paused comes to.
TEST_CASE("sliding: a move carried on whose rest does not fit stops for the disk, its work kept",
          "[sliding][resume][keepwork][parallel][slow]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  const ScratchDir scratch("slidekeepdiskstop");
  const std::filesystem::path dir = scratch.path() / "paused";
  const PausedSearch p = pausedIn(wide, ownSearchNoReserve, dir);
  const SlideHalfBuiltRoom room = roomOf(wide, p, dir);
  CHECK(room.keptBytes > 0);
  CHECK(room.keptBytes < p.keptBytes);
  CHECK(room.usedBytes > room.keptBytes);
  CHECK(room.reserveBytes == 0);
  CHECK(room.passes == 1);
  CHECK(room.anewPasses == kSlideAutoParts);
  CHECK(room.restBytes > 0);
  // the disk on which the rest of the move just fits, and the one on which
  // it fits made again in the most passes
  const std::uint64_t fits = room.usedBytes + room.memoryBytes + room.restBytes;
  const std::uint64_t anew =
      room.usedBytes - room.keptBytes + room.memoryBytes + room.anewBytes;
  REQUIRE(anew < fits);

  for (const auto& [disk, drop] :
       {std::pair{fits - 1, true}, std::pair{anew, true}, std::pair{anew - 1, false}}) {
    INFO("a disk of " << disk << " bytes, " << fits << " for the rest of the move");
    SlideSearch s = ownSearchNoReserve(dir);
    s.pretendDiskBytes = disk;
    const SlideDiskStop d = stoppedBefore(wide, s, p, room);
    CHECK(s.diskHeldToFree);
    CHECK_FALSE(d.byLimit);
    CHECK(d.needBytes == room.memoryBytes + room.restBytes);
    CHECK(d.freeBytes == disk - room.usedBytes);
    CHECK(d.halfBuilt->fit.dropMakesRoom == drop);
    // reckoned again: the reserve a run leaves by default counts, and the
    // disk as it is now
    SlidingOptions o;
    static_cast<SlideSettings&>(o) = s;
    o.pretendDiskBytes = disk;
    CHECK_FALSE(halfBuiltFitNow(o, *d.halfBuilt).fits);
    o.pretendDiskBytes = fits + kSlideSaveReserve - 1;
    CHECK_FALSE(halfBuiltFitNow(o, *d.halfBuilt).fits);
    o.pretendDiskBytes = fits + kSlideSaveReserve;
    CHECK(halfBuiltFitNow(o, *d.halfBuilt).fits);
  }
  {
    INFO("parts asked for, as many as the move was cut in");
    SlideSearch s = ownSearchNoReserve(dir);
    s.parts = 1;
    s.pretendDiskBytes = fits - 1;
    const SlideDiskStop d = stoppedBefore(wide, s, p, room);
    CHECK(d.halfBuilt->room.anewPasses == 1);
    CHECK(d.halfBuilt->room.anewBytes == room.restBytes + room.keptBytes);
    CHECK_FALSE(d.halfBuilt->fit.dropMakesRoom);
  }
  const std::uint64_t levels = room.usedBytes - room.keptBytes;
  {
    INFO("the levels over the disk the search may take, without the runs kept");
    SlideSearch s = ownSearchNoReserve(dir);
    s.diskBudget = levels - 1;
    const SlideDiskStop d = stoppedBefore(wide, s, p, room);
    CHECK_FALSE(s.diskHeldToFree);
    CHECK(d.byLimit);
    CHECK(d.needBytes == room.restBytes);
    CHECK(d.freeBytes == 0);
    CHECK_FALSE(d.halfBuilt->fit.dropMakesRoom);
    CHECK(s.error.find("disk space it may use") != std::string::npos);
  }
  {
    INFO("the levels within it, the runs kept over it: the move goes on");
    const auto [work, folder] = copyOfWork(dir, p.folder, "limit");
    SlideSearch s = ownSearchNoReserve(work);
    s.diskBudget = levels;
    s.maxDepth = kSwitchMove + 1;
    CHECK_FALSE(findSlidePath(wide.puz, wide.pr(), *wide.start, s).has_value());
    INFO(s.error);
    CHECK(s.resumed);
    CHECK(s.blocksTakenUp == p.side.blocks->done);
    CHECK(s.keysTakenUp == p.side.blocks->keys);
    CHECK_FALSE((s.diskStop && s.diskStop->halfBuilt));
  }
  checkGoesOn(wide, ownSearchNoReserve, p, dir);
}

// What a pause kept of the move it cut short, told from the saved search's
// folder alone (halfBuiltIn: the move, its bytes, what of it is done) and
// only where a search carried on would take it up; dropped
// (dropHalfBuilt), the saved search as it was and the move made again, but
// never while a solve of the search's problem runs (it holds the problem's
// lock; one of the caller's own that runs without it is named), nor where
// that lock cannot be taken (here a folder in its file's place); and never
// a file the state names, whatever the sidecar names.
TEST_CASE("sliding: a saved search's half-built move is told, and dropped",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  const ScratchDir scratch("slidekeephalfbuilt");
  const std::filesystem::path dir = scratch.path() / "paused";
  const PausedSearch p = pausedIn(wide, ownSearch, dir);
  const std::optional<SlideHalfBuilt> h = halfBuiltIn(p.folder.string());
  REQUIRE(h.has_value());
  CHECK(h->folder == p.folder.string());
  CHECK(h->move == kSwitchMove + 1);
  CHECK(h->end == p.side.end);
  CHECK(h->bytes == p.keptBytes);
  CHECK(h->passes == 1);
  CHECK(h->passesDone == 0);
  CHECK(h->blockKeys == p.side.blocks->keys);
  CHECK(h->levelKeys == p.side.curKeys);
  CHECK(std::abs(h->share - static_cast<double>(p.side.blocks->keys) /
                                static_cast<double>(p.side.curKeys)) < 1e-12);
  {
    INFO("nothing told where nothing would be taken up");
    CHECK_FALSE(halfBuiltIn("").has_value());
    CHECK_FALSE(halfBuiltIn(dir.string()).has_value());
    const auto [gone, goneFolder] = copyOfWork(dir, p.folder, "run-gone");
    std::filesystem::remove(goneFolder / p.runs.back().filename());
    CHECK_FALSE(halfBuiltIn(goneFolder.string()).has_value());
    const auto [none, noneFolder] = copyOfWork(dir, p.folder, "no-sidecar");
    std::filesystem::remove(noneFolder / kSidecar);
    CHECK_FALSE(halfBuiltIn(noneFolder.string()).has_value());
    const auto [other, otherFolder] = copyOfWork(dir, p.folder, "other-level");
    SavedParts spoilt = p.side;
    spoilt.curBytes++;
    REQUIRE(writeSavedParts(otherFolder, spoilt));
    CHECK_FALSE(halfBuiltIn(otherFolder.string()).has_value());
  }
  {
    INFO("refused while a solve of the search's problem runs");
    FileLock lock;
    REQUIRE(lock.tryAcquire(solveLockPath(wide.puz, wide.pr(), dir.string())) ==
            FileLock::Outcome::Held);
    const Result<SlideDropped> refused = dropHalfBuilt(p.folder.string(), dir.string());
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().code == Errc::InvalidState);
    CHECK(halfBuiltIn(p.folder.string()).has_value());
    CHECK(keptIn(p, namesIn(p.folder)));
  }
  const std::string lockPath = solveLockPath(wide.puz, wide.pr(), dir.string());
  {
    INFO("refused while a solve of the caller's own runs without the lock");
    const Result<SlideDropped> refused =
        dropHalfBuilt(p.folder.string(), dir.string(), {"elsewhere.lock", lockPath});
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().code == Errc::InvalidState);
    CHECK(halfBuiltIn(p.folder.string()).has_value());
    CHECK(keptIn(p, namesIn(p.folder)));
  }
  {
    INFO("refused where the lock cannot be taken");
    std::filesystem::create_directories(lockPath);
    const Result<SlideDropped> refused = dropHalfBuilt(p.folder.string(), dir.string());
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().code == Errc::IoError);
    CHECK(refused.error().message.find("could not be taken") != std::string::npos);
    CHECK(halfBuiltIn(p.folder.string()).has_value());
    CHECK(keptIn(p, namesIn(p.folder)));
    std::filesystem::remove(lockPath);
  }
  {
    INFO("a sidecar that names the state's files: they stay, the runs go");
    const auto [named, namedFolder] = copyOfWork(dir, p.folder, "names-state-files");
    SavedParts spoilt = p.side;
    for (const std::string& name : p.ofState) {
      if (name != "state.bin") {
        spoilt.blocks->runs.emplace_back(name, 1);
      }
    }
    REQUIRE(spoilt.blocks->runs.size() > p.side.blocks->runs.size());
    REQUIRE(writeSavedParts(namedFolder, spoilt));
    REQUIRE(halfBuiltIn(namedFolder.string()).has_value());
    const Result<SlideDropped> d = dropHalfBuilt(namedFolder.string(), named.string());
    REQUIRE(d.has_value());
    CHECK(d->dropped);
    CHECK(namesIn(namedFolder) == p.ofState);
    CHECK((savedSets(namedFolder, p.keyWidth) == p.was));
  }
  const Result<SlideDropped> dropped = dropHalfBuilt(p.folder.string(), dir.string());
  REQUIRE(dropped.has_value());
  CHECK(dropped->dropped);
  CHECK(dropped->freed == p.keptBytes);
  CHECK(namesIn(p.folder) == p.ofState);
  CHECK((savedSets(p.folder, p.keyWidth) == p.was));
  CHECK_FALSE(halfBuiltIn(p.folder.string()).has_value());
  // (the lock let go, its file with it)
  CHECK(std::ranges::none_of(namesIn(dir), [](const std::string& name) {
    return name.ends_with(".lock");
  }));
  const Result<SlideDropped> again = dropHalfBuilt(p.folder.string(), dir.string());
  REQUIRE(again.has_value());
  CHECK_FALSE(again->dropped);
  CHECK(again->freed == 0);
  SlideSearch on = ownSearch(dir);
  const SearchEnd carried = runToEnd(wide, on);
  CHECK(on.resumed);
  CHECK(on.blocksTakenUp == 0);
  CHECK(on.keysTakenUp == 0);
  checkSameAsNever(wide, carried, ownSearch(scratch.path() / "whole"));
}

// Carried on asked to drop it (SlideSettings::dropHalfBuilt, the CLI's
// --slide-drop-half-built), a saved search takes up nothing of what a pause
// kept of the move it cut short: the sidecar and its runs go as it is taken
// up, the log says so, and the move is made again from its start, to what
// the search never paused comes to.
TEST_CASE("sliding: a search carried on asked to drop its half-built move makes the move again",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard wide = wideHeartBoard(true, 3);
  const ScratchDir scratch("slidekeepdropasked");
  const std::filesystem::path dir = scratch.path() / "paused";
  const PausedSearch p = pausedIn(wide, ownSearch, dir);
  REQUIRE(halfBuiltIn(p.folder.string()).has_value());
  SlideSearch s = ownSearch(dir);
  s.dropHalfBuilt = true;
  s.maxDepth = kSwitchMove + 1;
  std::mutex logMutex;
  std::vector<std::string> log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    if (level == LogLevel::Info) {
      log.push_back(line);
    }
  };
  CHECK_FALSE(findSlidePath(wide.puz, wide.pr(), *wide.start, s).has_value());
  INFO(s.error);
  CHECK(s.resumed);
  CHECK(s.depth == kSwitchMove + 1);
  CHECK(s.blocksTakenUp == 0);
  CHECK(s.keysTakenUp == 0);
  CHECK(s.partsTakenUp == 0);
  CHECK(says(log, "The work a pause kept of move " + std::to_string(kSwitchMove + 1) + " (" +
                      bytesText(p.keptBytes) + ") is dropped, as asked: that move is made again "
                                               "from its start."));
  // (the move made, every file there is the state's: the runs' names may
  // be the new levels' now)
  CHECK_FALSE(std::filesystem::exists(p.folder / kSidecar));
  CHECK_THAT(unnamedFiles(p.folder), Catch::Matchers::IsEmpty());
  CHECK_FALSE(halfBuiltIn(p.folder.string()).has_value());
  SlideSearch on = ownSearch(dir);
  const SearchEnd carried = runToEnd(wide, on);
  CHECK(on.resumed);
  checkSameAsNever(wide, carried, ownSearch(scratch.path() / "whole"));
}

// The sidecar that names what a pause kept is written last, beside the
// state; where it cannot be (here a folder in the way of its temporary
// file), the work is not kept after all, though the stop told it as kept:
// a Warning says so, the stop no longer tells the move
// (SlideStopProgress::move), the runs go, and the next run makes the move
// again, to the end the search never paused comes to.
TEST_CASE("sliding: a pause whose sidecar cannot be written says the move's work is not kept",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  const ScratchDir scratch("slidekeepsidecarfails");
  const std::filesystem::path dir = scratch.path() / "work";
  SlideSearch s = nestedIn(dir, 0);
  s.stopAtGrab = kInFirstPass;
  s.maxDepth = static_cast<unsigned int>(kInFirstPass.move + 1);
  SlideStopProgress stop;
  s.stopProgress = &stop;
  const std::filesystem::path folder = dir / searchName(small.puz, small.pr(), *small.start, s).folder;
  const std::filesystem::path blocker = folder / (kSidecar + ".tmp");
  std::uint64_t toldMove = 0;
  s.onKeptSave = [&](SlideKeptStep step) {
    if (step == SlideKeptStep::StateWritten) {
      toldMove = stop.move.load();
      std::filesystem::create_directories(blocker);
    }
  };
  std::mutex logMutex;
  std::vector<std::pair<LogLevel, std::string>> log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.emplace_back(level, line);
  };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  std::filesystem::remove(blocker);
  REQUIRE(s.grabStopped.has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK(s.saved);
  CHECK(s.savedAsStopped);
  CHECK(s.depth == kInFirstPass.move);
  CHECK(toldMove == kInFirstPass.move + 1);
  CHECK(stop.move.load() == 0);
  const std::string warned = "The work of move " + std::to_string(kInFirstPass.move + 1) +
                             " could not be kept (" + kSidecar +
                             " could not be written beside the search's state): the search is "
                             "saved at its last whole move, and that move is made again when it "
                             "is carried on.";
  CHECK(std::ranges::count(log, std::pair{LogLevel::Warning, warned}) == 1);
  CHECK((!s.blocksKept.has_value() || !s.blocksKept->saved));
  CHECK(s.partsKept == 0);
  CHECK_FALSE(std::filesystem::exists(folder / kSidecar));
  CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
  checkAsBetween(savedSets(folder, s.keyWidth), stoppedAt(bothEnds(small), kInFirstPass.move));
  SlideSearch on = nestedIn(dir, 0);
  const SearchEnd carried = runToEnd(small, on);
  CHECK(on.resumed);
  CHECK(on.blocksTakenUp == 0);
  CHECK(on.keysTakenUp == 0);
  checkSameAsNever(small, carried, nestedIn(scratch.path() / "whole", 0));
}

// A pause in a later pass of a move made in parts whose last runs cannot be
// written keeps the passes done, which need no flush (group C): only what
// the pass halted had expanded is lost, which a Warning says (the stop told
// the move's work as kept), the stop goes on telling the move, whose passes
// its save writes, and the search carried on goes on with the pass halted,
// from its first block, to what the search never paused comes to.
TEST_CASE("sliding: a pause in a later pass that cannot write its runs keeps the passes done",
          "[sliding][parts][resume][keepwork][parallel]") {
  const GridBoard small = settledHeartBoard(284);
  const TakeUpKind kind = inParts(small, 3);
  const ScratchDir scratch("slidekeeppassnowrite");
  const std::filesystem::path dir = scratch.path() / "work";
  // (the search keeps its sets in memory, the parts of the pass done among
  // them: the first file it writes is a run of the pause's, which fails
  // once; the save's are written)
  SlideSearch s = kind.make(dir);
  s.stopAtGrab = kInPassOne;
  s.maxDepth = static_cast<unsigned int>(kInPassOne.move + 1);
  s.failWriteAt = 1;
  s.failWriteOnce = true;
  SlideStopProgress told;
  s.stopProgress = &told;
  const std::filesystem::path folder = dir / searchName(small.puz, small.pr(), *small.start, s).folder;
  std::mutex logMutex;
  LeveledLog log;
  s.onLog = [&](LogLevel level, const std::string& line) {
    const std::lock_guard<std::mutex> lock(logMutex);
    log.emplace_back(level, line);
  };
  CHECK_FALSE(findSlidePath(small.puz, small.pr(), *small.start, s).has_value());
  REQUIRE(s.grabStopped.has_value());
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK(s.saved);
  CHECK(s.savedAsStopped);
  CHECK(s.depth == kInPassOne.move);
  CHECK(s.storeFailure == SlideOutcome::NoPath);
  checkUnkeptOnce(log, unkeptLine(kInPassOne.move, flushWhy(folder), true));
  CHECK(told.flushTotalBytes.load() > 0);
  CHECK(told.move.load() == kInPassOne.move + 1);
  // the pass done is kept, and nothing of the pass halted
  CHECK(s.partsKept == 1);
  CHECK_FALSE(s.blocksKept.has_value());
  SavedParts side;
  REQUIRE(readSavedParts(folder, side));
  CHECK(side.nextPass == 1);
  CHECK_FALSE(side.blocks.has_value());
  CHECK_THAT(unnamedFiles(folder), Catch::Matchers::IsEmpty());
  SlideSearch on = kind.make(dir);
  const SearchEnd carried = runToEnd(small, on);
  CHECK(on.resumed);
  CHECK(on.partsTakenUp == 1);
  CHECK(on.blocksTakenUp == 0);
  CHECK(on.keysTakenUp == 0);
  checkSameAsNever(small, carried, kind.make(scratch.path() / "whole"));
}
