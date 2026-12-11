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
// Until group D keeps a move's work, a stop there throws the move's work
// away and Continue makes it again: these cases are the baseline D.2 to
// D.6 must keep, and D.4 adds that the work kept was used
// (KeepWorkResult::blocksTakenUp).
#include "keepwork_harness.h"
#include "sliding_test_helpers.h"

#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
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
