// SPDX-License-Identifier: GPL-3.0-or-later
// The slide search's saved searches: a stopped search saved and carried on,
// the save points, the disk it may take, damaged and older saved files,
// what the log tells of them (cleanup item 21.2 moved these cases here from
// test_sliding.cpp, which has the search's own).
#include "../model/model_test_helpers.h"
#include "../scratch_dir.h"
#include "file_size_limit.h"
#include "slide_levels_test_helpers.h"
#include "sliding_test_helpers.h"
#include "solve_session_test_access.h"

#include "shapelogic/base/memory_share.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/base/system.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/assembler.h"
#include "shapelogic/solve/disasm_to_moves.h"
#include "shapelogic/solve/slide_key.h"
#include "shapelogic/solve/slide_levels.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_session.h"
#include "shapelogic/solve/solver_type.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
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

// A search stopped by its token is saved in its folder, and a search of the
// same start carries it on to the same path, counting what was searched
// once; without `resume` the saved search is thrown away.
TEST_CASE("sliding: a stopped search is saved and carried on", "[sliding][resume][parallel]") {
  const ScratchDir scratch("slideresume");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);

  SlideSearch straight;
  straight.threads = 2;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());

  // stopped once it has visited a few thousand arrangements
  StopSource stop;
  std::atomic<std::uint64_t> progress{0};
  SlideSearch first;
  first.threads = 2;
  first.workDir = dir.string();
  first.progress = &progress;
  first.stop = stop.token();
  std::atomic<bool> done{false};
  std::thread watcher([&] {
    while (!done.load()) {
      if (progress.load() >= 4000) {
        stop.request(StopKind::Pause);
        return;
      }
      std::this_thread::yield();
    }
  });
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
  done.store(true);
  watcher.join();
  REQUIRE(first.outcome == SlideOutcome::Stopped);
  CHECK(first.saved);
  CHECK(first.visited >= 4000);
  CHECK(first.visited < straight.visited);
  // the progress was told what the search kept (a level cut short is not)
  CHECK(progress.load() == first.visited);
  CHECK(std::filesystem::is_directory(dir));
  CHECK_FALSE(std::filesystem::is_empty(dir));

  SlideSearch second;
  second.threads = 3;
  second.workDir = dir.string();
  // carried on, it adds only what it visits now
  second.progress = &progress;
  const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
  REQUIRE(rest.has_value());
  CHECK(second.resumed);
  CHECK_FALSE(second.saved);
  CHECK(second.outcome == SlideOutcome::Found);
  CHECK(rest->getMoves() == 81);
  CHECK(placesAlong(*rest) == placesAlong(*whole));
  CHECK(second.visited == straight.visited);
  CHECK(progress.load() == straight.visited);
  // the folder goes with the search
  CHECK(std::filesystem::is_empty(dir));

  // saved again, and thrown away by a search that does not resume
  StopSource again;
  again.request(StopKind::Pause);
  SlideSearch third;
  third.workDir = dir.string();
  third.stop = again.token();
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, third).has_value());
  CHECK(third.outcome == SlideOutcome::Stopped);
  CHECK(third.saved);
  SlideSearch fresh;
  fresh.workDir = dir.string();
  fresh.resume = false;
  REQUIRE(findSlidePath(f.puz, f.pr(), *f.start, fresh).has_value());
  CHECK_FALSE(fresh.resumed);
  CHECK(fresh.visited == straight.visited);

  // discardSaved throws the problem's saved searches away
  StopSource once;
  once.request(StopKind::Pause);
  SlideSearch other;
  other.workDir = dir.string();
  other.stop = once.token();
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, other).has_value());
  CHECK(other.saved);
  CHECK(std::filesystem::exists(dir));
  // savedFolders names its folder (what the app's cache manager links to the puzzle)
  const std::vector<std::string> folders = savedFolders(f.puz, f.pr(), dir.string());
  REQUIRE(folders.size() == 1);
  CHECK(std::filesystem::path(folders[0]).parent_path() == dir);
  CHECK(std::filesystem::path(folders[0]).filename().string().starts_with("slide-"));
  CHECK(savedFolders(f.puz, f.pr(), "").empty());
  discardSaved(f.puz, f.pr(), dir.string());
  CHECK(savedFolders(f.puz, f.pr(), dir.string()).empty());
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

// Cleanup 17.1. A search from the start alone ends when a thread meets the
// goal; the level is then gone through again for its first arrangement
// with a move to the goal, so that every run gives one path. That pass was
// on one thread, told nobody and heard no stop. Now it is on every thread,
// a part of the move (SlidePhase::Goal), and a stop in it leaves the search
// saved with the level to expand again.
TEST_CASE("sliding: the move to the goal is looked for on every thread, told, and can be stopped",
          "[sliding][resume][parallel]") {
  // Eight unit pieces told apart on a 3x3 tray, three of them to bring to
  // the far corners: the goal is no one arrangement, so the search runs
  // from the start alone, and its last level holds thousands.
  std::vector<SlideBlock> blocks;
  for (int i = 0; i < 8; i++) {
    blocks.push_back({1, 1, i % 3, i / 3, -1, -1});
  }
  blocks[0].goalX = 2;
  blocks[0].goalY = 2;
  blocks[2].goalX = 0;
  blocks[2].goalY = 2;
  blocks[6].goalX = 2;
  blocks[6].goalY = 0;
  auto fresh = [&blocks](unsigned int threads) {
    SlideSearch s;
    s.likePiecesApart = true;
    s.threads = threads;
    return std::pair<SlideFixture, SlideSearch>(slideFixture(3, 3, blocks), std::move(s));
  };

  // one path on any number of threads; and whenever the watcher catches
  // the part being told, never more done than there is
  std::vector<int> places;
  unsigned int moves = 0;
  for (const unsigned int threads : {1U, 2U, 7U}) {
    auto [f, search] = fresh(threads);
    SlidePhaseProgress phase;
    search.phase = &phase;
    std::atomic<bool> done{false};
    std::atomic<bool> over{false};
    std::thread watcher([&] {
      while (!done.load()) {
        if (phase.phase.load(std::memory_order_acquire) == SlidePhase::Goal &&
            phase.done.load() > phase.total.load() && phase.total.load() != 0) {
          over.store(true);
        }
      }
    });
    const std::optional<Separation> path = findSlidePath(f.puz, f.pr(), *f.start, search);
    done.store(true);
    watcher.join();
    REQUIRE(path.has_value());
    CHECK(search.outcome == SlideOutcome::Found);
    CHECK(oneMoverPerStep(*path));
    CHECK_FALSE(over.load());
    CHECK(phase.phase.load() == SlidePhase::None);
    if (places.empty()) {
      places = placesAlong(*path);
      moves = path->getMoves();
    } else {
      CHECK(placesAlong(*path) == places);
    }
  }
  CHECK(moves > 10);

  // Stopped while it looks, by a thread that asks when it sees the part
  // told: tried until a stop lands in it (a few milliseconds of the search;
  // alone on the machine the first try does, with twenty of these cases
  // side by side one of the first three did, in 80 runs). The search is
  // then saved, and carried on finds the same path.
  const ScratchDir scratch("slidegoalstop");
  bool landed = false;
  for (int attempt = 0; attempt < 60 && !landed; attempt++) {
    const std::filesystem::path dir = scratch.path() / ("work" + std::to_string(attempt));
    auto [f, search] = fresh(2);
    StopSource stop;
    SlidePhaseProgress phase;
    search.phase = &phase;
    search.workDir = dir.string();
    search.stop = stop.token();
    std::atomic<bool> done{false};
    std::atomic<bool> asked{false};
    std::thread watcher([&] {
      while (!done.load()) {
        if (phase.phase.load(std::memory_order_acquire) == SlidePhase::Goal) {
          stop.request(StopKind::Pause);
          asked.store(true);
          return;
        }
      }
    });
    const std::optional<Separation> path = findSlidePath(f.puz, f.pr(), *f.start, search);
    done.store(true);
    watcher.join();
    if (path.has_value()) {
      // the stop came after the last block was taken, or not at all
      CHECK(placesAlong(*path) == places);
      continue;
    }
    REQUIRE(asked.load());
    REQUIRE(search.outcome == SlideOutcome::Stopped);
    CHECK(search.saved);
    CHECK(phase.phase.load() == SlidePhase::None);
    landed = true;

    // (the same puzzle: a saved search is its problem's)
    SlideSearch second = fresh(3).second;
    second.workDir = dir.string();
    const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
    REQUIRE(rest.has_value());
    CHECK(second.resumed);
    CHECK(second.outcome == SlideOutcome::Found);
    CHECK(placesAlong(*rest) == places);
  }
  CHECK(landed);
}

// A paused search tells what it writes as it saves itself (its levels
// still in memory); an aborted one writes nothing, and its folder goes.
TEST_CASE("sliding: a paused search tells its save, an aborted one saves nothing",
          "[sliding][resume]") {
  const ScratchDir scratch("slidestop");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);

  StopSource pause;
  pause.request(StopKind::Pause);
  SlideStopProgress told;
  SlideSearch paused;
  paused.workDir = dir.string();
  paused.stop = pause.token();
  paused.stopProgress = &told;
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, paused).has_value());
  REQUIRE(paused.outcome == SlideOutcome::Stopped);
  CHECK(paused.saved);
  CHECK(told.saving.load());
  CHECK(told.totalBytes.load() > 0);
  CHECK(told.doneBytes.load() == told.totalBytes.load());
  CHECK_FALSE(std::filesystem::is_empty(dir));

  // an abort carries nothing on: the saved search is not written again, and goes
  StopSource abort;
  abort.request(StopKind::Abort);
  SlideStopProgress none;
  SlideSearch aborted;
  aborted.workDir = dir.string();
  aborted.stop = abort.token();
  aborted.stopProgress = &none;
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, aborted).has_value());
  CHECK(aborted.outcome == SlideOutcome::Stopped);
  CHECK_FALSE(aborted.saved);
  CHECK_FALSE(none.saving.load());
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

// A save point stops the level search between two levels: the level under
// way is finished, nothing is searched twice when the search is carried
// on, and a run that is asked at once still gets a level further, so a
// search saved after every level reaches its end all the same (a stop
// cuts the level short, and a stop a level could never get through).
TEST_CASE("sliding: a save point stops a search between two levels",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidesavepoint");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);

  SlideSearch straight;
  straight.threads = 2;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());

  // asked for before every run begins: each run searches one level
  StopSource point;
  point.request(StopKind::Pause);
  std::atomic<std::uint64_t> progress{0};
  std::uint64_t depth = 0;
  std::uint64_t visited = 0;
  unsigned int runs = 0;
  std::optional<Separation> path;
  for (;;) {
    SlideStopProgress told;
    SlideSearch run;
    run.threads = 2;
    run.workDir = dir.string();
    run.progress = &progress;
    run.savePoint = point.token();
    run.stopProgress = &told;
    path = findSlidePath(f.puz, f.pr(), *f.start, run);
    runs++;
    CHECK(run.resumed == (runs > 1));
    if (path.has_value()) {
      CHECK(run.outcome == SlideOutcome::Found);
      CHECK_FALSE(run.saved);
      visited = run.visited;
      break;
    }
    REQUIRE(run.outcome == SlideOutcome::Stopped);
    REQUIRE(run.saved);
    // it tells its save as a paused search does
    CHECK(told.saving.load());
    // exactly a level further, and what it visited is kept: no level was
    // cut short
    REQUIRE(run.depth == depth + 1);
    CHECK(run.visited > visited);
    CHECK(progress.load() == run.visited);
    depth = run.depth;
    visited = run.visited;
    REQUIRE(runs < 200);
  }
  CHECK(runs > 40);
  CHECK(path->getMoves() == 81);
  CHECK(placesAlong(*path) == placesAlong(*whole));
  // every arrangement was visited once, whatever the stops in between
  CHECK(visited == straight.visited);
  CHECK(progress.load() == straight.visited);
  CHECK(std::filesystem::is_empty(dir));

  // with nowhere to save, a save point lets the search run to its end
  SlideSearch nowhere;
  nowhere.threads = 2;
  nowhere.savePoint = point.token();
  const std::optional<Separation> through = findSlidePath(f.puz, f.pr(), *f.start, nowhere);
  REQUIRE(through.has_value());
  CHECK(nowhere.outcome == SlideOutcome::Found);
  CHECK(nowhere.visited == straight.visited);
  CHECK(placesAlong(*through) == placesAlong(*whole));

  // a stop asked for with it wins: the search stops at once, as paused
  StopSource stop;
  stop.request(StopKind::Pause);
  SlideSearch both;
  both.workDir = dir.string();
  both.savePoint = point.token();
  both.stop = stop.token();
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, both).has_value());
  CHECK(both.outcome == SlideOutcome::Stopped);
  CHECK(both.saved);
  CHECK(both.depth == 0);
  discardSaved(f.puz, f.pr(), dir.string());
  std::filesystem::remove_all(dir);
}

// A disk nearly full (here: a reserve larger than any disk) stops the
// search while it can still save itself, and once there is room again a
// search of the same start carries it on to the same path.
TEST_CASE("sliding: a search stops with room to save itself", "[sliding][resume]") {
  const ScratchDir scratch("slidereserve");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);

  SlideSearch straight;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());

  SlideSearch full;
  full.workDir = dir.string();
  full.memoryLevelBytes = 1;
  full.diskReserve = std::uint64_t{1} << 62;
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, full).has_value());
  REQUIRE(full.outcome == SlideOutcome::Disk);
  CHECK(full.saved);
  CHECK(full.diskHeldToFree);
  CHECK(full.error.find("The disk is nearly full") != std::string::npos);
  CHECK_FALSE(std::filesystem::is_empty(dir));

  SlideSearch room;
  room.workDir = dir.string();
  room.memoryLevelBytes = 1;
  const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, room);
  REQUIRE(rest.has_value());
  CHECK(room.resumed);
  CHECK(rest->getMoves() == 81);
  CHECK(placesAlong(*rest) == placesAlong(*whole));
  CHECK(room.visited == straight.visited);
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

// A search with the stops of a grid cell as one is saved and carried on as
// any other; one saved with every stop told apart (or before there were
// loose stops) is carried on as it was begun.
TEST_CASE("sliding: a search with the stops of a grid cell as one is carried on",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slideloose");
  const std::filesystem::path dir = scratch.path() / "work";
  auto gridSearch = [] {
    SlideSearch s;
    s.nested = true;
    s.grid = 3;
    s.threads = 2;
    return s;
  };
  auto stoppedAt = [&](const GridBoard& g, std::uint64_t depth, bool apart = false) {
    StopSource stop;
    SlideSearch first = gridSearch();
    first.gridStopsApart = apart;
    first.workDir = dir.string();
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at >= depth) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    CHECK(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    CHECK(first.looseStops == !apart);
    return first.visited;
  };

  const GridBoard g = cupsAndUnits(true);
  SlideSearch straight = gridSearch();
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(whole.has_value());
  const std::uint64_t before = stoppedAt(g, 3);
  CHECK(before < straight.visited);
  SlideSearch second = gridSearch();
  second.workDir = dir.string();
  const std::optional<Separation> rest = findSlidePath(g.puz, g.pr(), *g.start, second);
  REQUIRE(rest.has_value());
  CHECK(second.resumed);
  CHECK(second.looseStops);
  CHECK(rest->getMoves() == whole->getMoves());
  checkGridPath(g, *rest);
  // the level the path is found on ends where the threads happen to be, so
  // the two counts are only near each other; the search below, with no
  // path, counts every arrangement once
  CHECK(second.visited > before);

  // a search with no path: carried on, the arrangements of the whole one
  const GridBoard none = cupsAndUnits(false, 2);
  SlideSearch all = gridSearch();
  CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, all).has_value());
  REQUIRE(all.outcome == SlideOutcome::NoPath);
  CHECK(stoppedAt(none, 6) < all.visited);
  SlideSearch on = gridSearch();
  on.workDir = dir.string();
  CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, on).has_value());
  CHECK(on.resumed);
  CHECK(on.outcome == SlideOutcome::NoPath);
  CHECK(on.visited == all.visited);

  // The same with the stops told apart. (A search stopped between two
  // levels is saved with one still to go into those the one-way moves are
  // looked for in; carried on, it puts the level there.)
  SlideSearch allApart = gridSearch();
  allApart.gridStopsApart = true;
  CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, allApart).has_value());
  CHECK(stoppedAt(none, 6, true) < allApart.visited);
  SlideSearch onApart = gridSearch();
  onApart.gridStopsApart = true;
  onApart.workDir = dir.string();
  CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, onApart).has_value());
  CHECK(onApart.resumed);
  CHECK_FALSE(onApart.looseStops);
  CHECK(onApart.outcome == SlideOutcome::NoPath);
  CHECK(onApart.visited == allApart.visited);

  // saved with the stops told apart, it is carried on so
  StopSource once;
  once.request(StopKind::Pause);
  SlideSearch old = gridSearch();
  old.gridStopsApart = true;
  old.workDir = dir.string();
  old.stop = once.token();
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, old).has_value());
  CHECK(old.saved);
  SlideSearch later = gridSearch();
  later.workDir = dir.string();
  const std::optional<Separation> same = findSlidePath(g.puz, g.pr(), *g.start, later);
  REQUIRE(same.has_value());
  CHECK(later.resumed);
  CHECK_FALSE(later.looseStops);
  CHECK(same->getMoves() == whole->getMoves());
  // and the next search of the start has them as one again
  SlideSearch next = gridSearch();
  next.workDir = dir.string();
  REQUIRE(findSlidePath(g.puz, g.pr(), *g.start, next).has_value());
  CHECK_FALSE(next.resumed);
  CHECK(next.looseStops);
  std::filesystem::remove_all(dir);
}

// A grid search saved with every position numbered, as the builds before
// the stops were numbered saved them, is carried on as it was begun. The
// A/B switch itself does not take up a search saved without it.
TEST_CASE("sliding: a grid search saved with every position numbered is carried on",
          "[sliding][resume]") {
  const ScratchDir scratch("slideplain");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = cupsAndUnits(true);
  for (const bool nested : {true, false}) {
    INFO("nested " << nested);
    // one thread, so that the level the path is found on counts the same
    // arrangements each time
    auto gridSearch = [&] {
      SlideSearch s;
      s.nested = nested;
      s.grid = 3;
      s.threads = 1;
      return s;
    };
    auto stopped = [&](bool plainKeys) {
      StopSource stop;
      SlideSearch first = gridSearch();
      first.plainKeys = plainKeys;
      first.workDir = dir.string();
      first.stop = stop.token();
      first.onDepth = [&](std::uint64_t at) {
        if (at >= 3) {
          stop.request(StopKind::Pause);
        }
      };
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      CHECK(first.outcome == SlideOutcome::Stopped);
      CHECK(first.saved);
    };
    SlideSearch straight = gridSearch();
    const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);

    stopped(true);
    SlideSearch later = gridSearch();
    later.workDir = dir.string();
    const std::optional<Separation> rest = findSlidePath(g.puz, g.pr(), *g.start, later);
    CHECK(later.resumed);
    CHECK(later.looseStops == straight.looseStops);
    CHECK(later.outcome == straight.outcome);
    CHECK(later.visited == straight.visited);
    REQUIRE(rest.has_value() == whole.has_value());
    if (rest) {
      CHECK(placesAlong(*rest) == placesAlong(*whole));
    }

    // saved with the stops numbered: the switch begins its own search
    stopped(false);
    SlideSearch other = gridSearch();
    other.plainKeys = true;
    other.workDir = dir.string();
    (void)findSlidePath(g.puz, g.pr(), *g.start, other);
    CHECK_FALSE(other.resumed);
    CHECK(other.visited == straight.visited);
    SlideSearch own = gridSearch();
    own.workDir = dir.string();
    (void)findSlidePath(g.puz, g.pr(), *g.start, own);
    CHECK(own.resumed);
    CHECK(own.visited == straight.visited);
  }

  // without a grid every position is a stop: the keys, and so the saved
  // searches, are the same with the switch and without
  const SlideFixture f = eightPuzzle();
  StopSource stop;
  SlideSearch first;
  first.plainKeys = true;
  first.workDir = dir.string();
  first.stop = stop.token();
  first.onDepth = [&](std::uint64_t at) {
    if (at >= 4) {
      stop.request(StopKind::Pause);
    }
  };
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
  CHECK(first.saved);
  SlideSearch second;
  second.workDir = dir.string();
  CHECK(findSlidePath(f.puz, f.pr(), *f.start, second).has_value());
  CHECK(second.resumed);
  std::filesystem::remove_all(dir);
}

// A search from both ends with nested slides is saved with what each end
// has been through and carried on to the fewest moves, stopped wherever.
TEST_CASE("sliding: a search from both ends with nested slides is carried on",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slideends");
  const std::filesystem::path dir = scratch.path() / "work";
  auto gridSearch = [] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    return s;
  };
  // stopped `depth` moves deep (both ends together) and saved
  auto stoppedAt = [&](const GridBoard& g, std::uint64_t depth, SlideSearch first) {
    StopSource stop;
    first.workDir = dir.string();
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at >= depth) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    CHECK(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    return first;
  };

  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch straight = gridSearch();
  const std::optional<Separation> whole = searched(g, straight, fromGoal);
  REQUIRE(whole.has_value());
  REQUIRE(fromGoal);
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= 14);
  for (const std::uint64_t depth : {1U, 2U, 5U, 8U, moves - 3U, moves - 1U}) {
    INFO("stopped " << depth << " moves deep");
    const SlideSearch first = stoppedAt(g, depth, gridSearch());
    CHECK_FALSE(first.looseStops);
    SlideSearch second = gridSearch();
    second.threads = 3;
    second.workDir = dir.string();
    const std::optional<Separation> rest = searched(g, second, fromGoal);
    REQUIRE(rest.has_value());
    CHECK(second.resumed);
    CHECK_FALSE(second.looseStops);
    CHECK(rest->getMoves() == moves);
    checkGridPath(g, *rest);
    if (depth + 6 < moves) {
      CHECK(fromGoal);
    }
    CHECK(std::filesystem::is_empty(dir));
  }

  // no path: carried on, the arrangements of the whole search
  const GridBoard none = swappedBlocks();
  SlideSearch all = gridSearch();
  CHECK_FALSE(searched(none, all, fromGoal).has_value());
  REQUIRE(all.outcome == SlideOutcome::NoPath);
  CHECK(fromGoal);
  for (const std::uint64_t depth : {2U, 3U, 6U}) {
    INFO("stopped " << depth << " moves deep");
    CHECK(stoppedAt(none, depth, gridSearch()).visited < all.visited);
    SlideSearch on = gridSearch();
    on.workDir = dir.string();
    CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, on).has_value());
    CHECK(on.resumed);
    CHECK(on.outcome == SlideOutcome::NoPath);
    CHECK(on.visited == all.visited);
  }

  // saved from both ends, it is carried on so by the A/B switch too
  (void)stoppedAt(g, 3, gridSearch());
  SlideSearch switched = gridSearch();
  switched.oneEnd = true;
  switched.workDir = dir.string();
  const std::optional<Separation> same = searched(g, switched, fromGoal);
  REQUIRE(same.has_value());
  CHECK(switched.resumed);
  CHECK(fromGoal);
  CHECK(same->getMoves() == moves);

  // Saved from the start alone with the stops of a cell as one (as the
  // builds before the two ends saved it), it is carried on as it was begun:
  // those arrangements have no moves backwards.
  SlideSearch alone = gridSearch();
  alone.oneEnd = true;
  CHECK(stoppedAt(g, 3, alone).looseStops);
  SlideSearch later = gridSearch();
  later.workDir = dir.string();
  const std::optional<Separation> loose = searched(g, later, fromGoal);
  REQUIRE(loose.has_value());
  CHECK(later.resumed);
  CHECK(later.looseStops);
  CHECK_FALSE(fromGoal);
  CHECK(loose->getMoves() == moves);
  checkGridPath(g, *loose);

  // Saved from the start alone with the stops apart, it takes up the goal
  // end as it is carried on.
  alone.gridStopsApart = true;
  CHECK_FALSE(stoppedAt(g, 3, alone).looseStops);
  SlideSearch joined = gridSearch();
  joined.workDir = dir.string();
  const std::optional<Separation> apart = searched(g, joined, fromGoal);
  REQUIRE(apart.has_value());
  CHECK(joined.resumed);
  CHECK_FALSE(joined.looseStops);
  CHECK(fromGoal);
  CHECK(apart->getMoves() == moves);
  checkGridPath(g, *apart);

  // and a search with nothing saved goes from both ends again
  SlideSearch next = gridSearch();
  next.workDir = dir.string();
  REQUIRE(searched(g, next, fromGoal).has_value());
  CHECK_FALSE(next.resumed);
  CHECK(fromGoal);
  std::filesystem::remove_all(dir);
}

// A depth limit (SlideSearch::maxDepth) stops the level search before a
// level that would pass it, both ends counted, saved as a save point saves
// it: carried on at the same limit it searches nothing, and carried on with
// none it goes on to the path and the levels of a run with no limit.
TEST_CASE("sliding: a depth limit stops a search between two levels and saves it",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidemaxdepth");
  const std::filesystem::path dir = scratch.path() / "work";
  auto gridSearch = [] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    return s;
  };
  const GridBoard g = settledBoard(37);
  SlideSearch straight = gridSearch();
  LevelSizes all;
  all.watch(straight);
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(whole.has_value());
  REQUIRE(all.fromGoal());
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= 14);

  for (const unsigned int limit : {1U, 4U, moves - 3U, moves - 1U}) {
    INFO("stopped at " << limit << " moves");
    LevelSizes levels;
    SlideSearch first = gridSearch();
    first.workDir = dir.string();
    first.maxDepth = limit;
    levels.watch(first);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    CHECK(first.depth == limit);
    CHECK(levels.lines.size() == limit);
    CHECK(first.visited < straight.visited);

    // the same limit again: nothing more is searched, and it stays saved
    SlideSearch again = gridSearch();
    again.workDir = dir.string();
    again.maxDepth = limit;
    levels.watch(again);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, again).has_value());
    CHECK(again.resumed);
    REQUIRE(again.outcome == SlideOutcome::Stopped);
    CHECK(again.saved);
    CHECK(again.depth == limit);
    CHECK(again.visited == first.visited);
    CHECK(levels.lines.size() == limit);

    // no limit: the run that was never stopped, level for level
    SlideSearch rest = gridSearch();
    rest.workDir = dir.string();
    levels.watch(rest);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
    REQUIRE(path.has_value());
    CHECK(rest.resumed);
    CHECK(rest.outcome == SlideOutcome::Found);
    CHECK(levels.lines == all.lines);
    CHECK(rest.visited == straight.visited);
    CHECK(path->getMoves() == moves);
    CHECK(placesAlong(*path) == placesAlong(*whole));
    checkGridPath(g, *path);
    CHECK(std::filesystem::is_empty(dir));
  }

  // a limit the path is within: found as with none
  SlideSearch enough = gridSearch();
  enough.workDir = dir.string();
  enough.maxDepth = moves;
  const std::optional<Separation> within = findSlidePath(g.puz, g.pr(), *g.start, enough);
  REQUIRE(within.has_value());
  CHECK(enough.outcome == SlideOutcome::Found);
  CHECK(placesAlong(*within) == placesAlong(*whole));
  CHECK(std::filesystem::is_empty(dir));

  // with nowhere to save, it stops all the same
  SlideSearch nowhere = gridSearch();
  nowhere.maxDepth = 4;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, nowhere).has_value());
  CHECK(nowhere.outcome == SlideOutcome::Stopped);
  CHECK_FALSE(nowhere.saved);
  CHECK(nowhere.depth == 4);

  // and a search from the start alone (Klotski, no nesting) as well
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  SlideSearch klotski;
  klotski.threads = 2;
  const std::optional<Separation> eighty = findSlidePath(f.puz, f.pr(), *f.start, klotski);
  REQUIRE(eighty.has_value());
  SlideSearch part;
  part.threads = 2;
  part.workDir = dir.string();
  part.maxDepth = 30;
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, part).has_value());
  REQUIRE(part.outcome == SlideOutcome::Stopped);
  CHECK(part.saved);
  CHECK(part.depth == 30);
  SlideSearch on;
  on.threads = 2;
  on.workDir = dir.string();
  const std::optional<Separation> after = findSlidePath(f.puz, f.pr(), *f.start, on);
  REQUIRE(after.has_value());
  CHECK(on.resumed);
  CHECK(after->getMoves() == 81);
  CHECK(placesAlong(*after) == placesAlong(*eighty));
  CHECK(on.visited == klotski.visited);
  std::filesystem::remove_all(dir);
}

namespace {

// The files in the one search folder of a work folder, and the signature
// its state.bin begins with; nothing when there is not exactly one folder.
struct SavedFolder {
  std::size_t files = 0;
  std::string magic;
};

SavedFolder savedFolder(const std::filesystem::path& dir) {
  SavedFolder out;
  std::vector<std::filesystem::path> folders;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    if (e.is_directory()) {
      folders.push_back(e.path());
    }
  }
  if (folders.size() != 1) {
    return out;
  }
  for (const auto& e : std::filesystem::directory_iterator(folders.front(), ec)) {
    (void)e;
    out.files++;
  }
  std::ifstream in(folders.front() / "state.bin", std::ios::binary);
  char magic[8] = {};
  in.read(magic, sizeof(magic));
  if (in) {
    out.magic.assign(magic, sizeof(magic));
  }
  return out;
}

// An arrangement's places, piece by piece.
std::vector<int> placesOf(const State& st, unsigned int n) {
  std::vector<int> places;
  for (unsigned int i = 0; i < n; i++) {
    places.push_back(st.getX(i));
    places.push_back(st.getY(i));
  }
  return places;
}

}  // namespace

// A search that keeps a window of levels (SlideSettings::window) is saved
// under a state name of its own, with the window's levels and nothing
// else, and carried on to the meeting of a run that was never stopped:
// stopped between two levels or in the middle of one, at either end. A
// search that keeps every level never takes it up, nor the reverse. (Asked
// for the meeting alone, so that the search is over where its ends meet;
// the case after this one has the path's halves.)
TEST_CASE("sliding: a search with a window of levels is saved and carried on",
          "[sliding][window][resume][parallel]") {
  const ScratchDir scratch("slidewindow");
  const std::filesystem::path dir = scratch.path() / "work";
  const unsigned int window = 3;
  auto windowSearch = [&] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    s.window = window;
    s.meetingOnly = true;
    return s;
  };
  // a board both of whose ends come back to arrangements by one-way moves
  const GridBoard g = settledHeartBoard(284);
  const auto n = static_cast<unsigned int>(g.places.size());
  SlideSearch straight = windowSearch();
  LevelSizes all;
  all.watch(straight);
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, straight).has_value());
  REQUIRE(straight.outcome == SlideOutcome::Met);
  REQUIRE(straight.meeting.has_value());
  const SlideMeeting met = *straight.meeting;
  const unsigned int moves = met.fromStart + met.fromGoal;
  REQUIRE(moves >= 14);
  REQUIRE(straight.windowEdgeRepeats > 0);
  CHECK_FALSE(straight.saved);

  for (const bool betweenLevels : {true, false}) {
    for (const unsigned int depth : {1U, 2U, 5U, 8U, moves - 3U, moves - 1U}) {
      INFO("stopped " << depth << " moves deep, "
                      << (betweenLevels ? "between two levels" : "in the middle of a level"));
      LevelSizes levels;
      StopSource stop;
      SlideSearch first = windowSearch();
      first.workDir = dir.string();
      if (betweenLevels) {
        first.maxDepth = depth;
      } else {
        first.stop = stop.token();
        first.onDepth = [&](std::uint64_t at) {
          if (at >= depth) {
            stop.request(StopKind::Pause);
          }
        };
      }
      levels.watch(first);
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.outcome == SlideOutcome::Stopped);
      CHECK(first.saved);
      CHECK_FALSE(first.meeting.has_value());
      CHECK(first.depth == depth);
      // its own state name, and no file but the window's levels: three at
      // each end at the most, and the state
      const SavedFolder saved = savedFolder(dir);
      CHECK(saved.magic == "BTSLSV03");
      CHECK(saved.files >= 2);
      CHECK(saved.files <= 2 * window + 1);

      SlideSearch second = windowSearch();
      second.threads = 3;
      second.workDir = dir.string();
      levels.watch(second);
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
      CHECK(second.resumed);
      REQUIRE(second.outcome == SlideOutcome::Met);
      REQUIRE(second.meeting.has_value());
      CHECK(second.meeting->fromStart == met.fromStart);
      CHECK(second.meeting->fromGoal == met.fromGoal);
      CHECK(placesOf(second.meeting->board, n) == placesOf(met.board, n));
      CHECK(second.visited == straight.visited);
      CHECK(second.oneWayRepeats == straight.oneWayRepeats);
      CHECK(second.windowEdgeRepeats == straight.windowEdgeRepeats);
      CHECK(levels.lines == all.lines);
      CHECK(std::filesystem::is_empty(dir));
    }
  }

  // Not the search that keeps every level: another name, so neither takes
  // the other's saved search up, and each leaves the other's where it is.
  SlideSearch keeping = nestedSearch(3);
  keeping.threads = 2;
  CHECK(searchName(g.puz, g.pr(), *g.start, windowSearch()).folder !=
        searchName(g.puz, g.pr(), *g.start, keeping).folder);
  {
    SlideSearch first = windowSearch();
    first.workDir = dir.string();
    first.maxDepth = 6;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    SlideSearch full = keeping;
    full.workDir = dir.string();
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, full);
    REQUIRE(path.has_value());
    CHECK_FALSE(full.resumed);
    CHECK(path->getMoves() == moves);
    CHECK(savedFolder(dir).magic == "BTSLSV03");
    SlideSearch second = windowSearch();
    second.workDir = dir.string();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
    CHECK(second.resumed);
    CHECK(second.outcome == SlideOutcome::Met);
    CHECK(std::filesystem::is_empty(dir));
  }
  {
    SlideSearch first = keeping;
    first.workDir = dir.string();
    first.maxDepth = 6;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    const SavedFolder was = savedFolder(dir);
    CHECK(was.magic == "BTSLSV02");
    SlideSearch kept = windowSearch();
    kept.workDir = dir.string();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, kept).has_value());
    CHECK_FALSE(kept.resumed);
    CHECK(kept.outcome == SlideOutcome::Met);
    CHECK(kept.visited == straight.visited);
    CHECK(savedFolder(dir).files == was.files);
    SlideSearch second = keeping;
    second.workDir = dir.string();
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, second);
    REQUIRE(path.has_value());
    CHECK(second.resumed);
    CHECK(path->getMoves() == moves);
    CHECK(std::filesystem::is_empty(dir));
  }

  // Saved after every level as it runs: the folder never holds more than
  // the window's levels (a level that left the window is a file the last
  // save names, and goes with the save that follows at once), where the
  // search that keeps every level fills it level by level.
  std::size_t most[2] = {0, 0};
  std::uint64_t disk[2] = {0, 0};
  for (int k = 0; k < 2; k++) {
    SlideSearch saving = k == 0 ? windowSearch() : keeping;
    saving.workDir = dir.string();
    saving.autosaveEveryLevel = true;
    saving.onLevel = [&](const std::string&) {
      most[k] = std::max(most[k], savedFolder(dir).files);
    };
    (void)findSlidePath(g.puz, g.pr(), *g.start, saving);
    CHECK(saving.outcome == (k == 0 ? SlideOutcome::Met : SlideOutcome::Found));
    disk[k] = saving.diskBytes;
    CHECK(std::filesystem::is_empty(dir));
  }
  CHECK(most[0] >= window);
  CHECK(most[0] <= 2 * window + 1);
  CHECK(most[1] > 2 * most[0]);
  CHECK(disk[0] < disk[1]);
  std::filesystem::remove_all(dir);
}

namespace {

// The eight bytes a saved search's state.bin begins with; empty with none.
std::string stateMagic(const std::filesystem::path& folder) {
  std::ifstream in(folder / "state.bin", std::ios::binary);
  char magic[8] = {};
  in.read(magic, sizeof(magic));
  return in ? std::string(magic, sizeof(magic)) : std::string();
}

std::size_t filesIn(const std::filesystem::path& folder) {
  std::error_code ec;
  std::size_t n = 0;
  for (const auto& e : std::filesystem::directory_iterator(folder, ec)) {
    (void)e;
    n++;
  }
  return n;
}

}  // namespace

namespace {

// A folder's files as they are: each one's size, last write time and bytes.
struct FileSnapshot {
  std::uintmax_t size = 0;
  std::filesystem::file_time_type written;
  std::string bytes;
  bool operator==(const FileSnapshot&) const = default;
};

std::map<std::string, FileSnapshot> snapshot(const std::filesystem::path& folder) {
  std::map<std::string, FileSnapshot> out;
  for (const auto& e : std::filesystem::directory_iterator(folder)) {
    FileSnapshot& f = out[e.path().filename().string()];
    f.size = e.file_size();
    f.written = e.last_write_time();
    std::ifstream in(e.path(), std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    f.bytes = all.str();
  }
  return out;
}

// The folders in a work folder, by name.
std::set<std::string> foldersIn(const std::filesystem::path& dir) {
  std::set<std::string> out;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    out.insert(e.path().filename().string());
  }
  return out;
}

}  // namespace

// A saved search that keeps every level, from both ends with nested slides,
// is carried on with a window of levels (SlideSettings::windowFromSaved):
// its newest levels at each end become the window's, as links to its files
// (or copies), in a folder of the window's own name; the search goes on
// from the depth it was saved at to the path of a run that was never
// stopped, with as many arrangements visited as a search with the window
// from the first move, level for level. The saved search is left as it
// was, every file of it, and is carried on as ever afterwards. One that is
// not such a search, or none at all, is refused, and nothing is searched
// or changed.
TEST_CASE("sliding: a saved search that keeps every level is carried on with a window of levels",
          "[sliding][window][resume][parallel]") {
  const ScratchDir scratch("slidefromsaved");
  const std::filesystem::path dir = scratch.path() / "work";
  const unsigned int window = 3;
  auto keeping = [] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    return s;
  };
  auto windowed = [&](bool copy) {
    SlideSearch s = keeping();
    s.threads = 3;
    s.window = window;
    s.windowFromSaved = true;
    // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
    s.keepSaved = true;
    s.copySavedLevels = copy;
    s.workDir = dir.string();
    return s;
  };
  // a board both of whose ends come back to arrangements by one-way moves,
  // with copies of a piece
  const GridBoard g = settledHeartBoard(284);
  SlideSearch straight = keeping();
  LevelSizes all;
  all.watch(straight);
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(whole.has_value());
  REQUIRE(all.fromGoal());
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= 14);
  // with the window from the first move: its levels, then the halves'
  SlideSearch fresh = windowed(false);
  fresh.windowFromSaved = false;
  fresh.workDir.clear();
  LevelSizes freshLevels;
  freshLevels.watch(fresh);
  const std::optional<Separation> freshPath = findSlidePath(g.puz, g.pr(), *g.start, fresh);
  REQUIRE(freshPath.has_value());
  REQUIRE(freshPath->getMoves() == moves);
  REQUIRE(freshLevels.lines.size() > moves);
  // (the level the ends meet at has no line)
  CHECK(std::vector<std::string>(freshLevels.lines.begin(),
                                 freshLevels.lines.begin() +
                                     static_cast<std::ptrdiff_t>(all.lines.size())) == all.lines);
  const std::string fullFolder =
      (dir / searchName(g.puz, g.pr(), *g.start, keeping()).folder).string();
  const std::string windowFolder =
      (dir / searchName(g.puz, g.pr(), *g.start, windowed(false)).folder).string();
  REQUIRE(fullFolder != windowFolder);

  for (const bool copy : {false, true}) {
    for (const bool betweenLevels : {true, false}) {
      for (const unsigned int depth : {1U, 2U, 3U, moves - 3U, moves - 1U}) {
        // (copies: a few, between two levels)
        if (copy && (!betweenLevels || depth == 1U || depth == moves - 3U)) {
          continue;
        }
        INFO("stopped " << depth << " moves deep, "
                        << (betweenLevels ? "between two levels" : "in the middle of a level")
                        << (copy ? ", the levels copied" : ", the levels linked"));
        LevelSizes levels;
        StopSource stop;
        SlideSearch first = keeping();
        first.workDir = dir.string();
        if (betweenLevels) {
          first.maxDepth = depth;
        } else {
          first.stop = stop.token();
          first.onDepth = [&](std::uint64_t at) {
            if (at >= depth) {
              stop.request(StopKind::Pause);
            }
          };
        }
        levels.watch(first);
        CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
        REQUIRE(first.outcome == SlideOutcome::Stopped);
        REQUIRE(first.saved);
        CHECK(first.depth == depth);
        CHECK(stateMagic(fullFolder) == "BTSLSV02");
        const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);

        // made, and stopped at once (at the depth it is made at: nothing
        // searched), to look at what it holds
        SlideSearch made = windowed(copy);
        made.maxDepth = depth;
        CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
        REQUIRE(made.outcome == SlideOutcome::Stopped);
        CHECK(made.resumed);
        CHECK(made.saved);
        CHECK(made.convertedFrom == fullFolder);
        CHECK(made.visited == first.visited);
        CHECK(foldersIn(dir) == std::set<std::string>{
                                    std::filesystem::path(fullFolder).filename().string(),
                                    std::filesystem::path(windowFolder).filename().string()});
        CHECK(stateMagic(windowFolder) == "BTSLSV03");
        CHECK(filesIn(windowFolder) >= 2);
        CHECK(filesIn(windowFolder) <= 2 * window + 1);
        for (const auto& e : std::filesystem::directory_iterator(windowFolder)) {
          const std::string name = e.path().filename().string();
          if (name == "state.bin") {
            continue;
          }
          INFO(name);
          REQUIRE(was.contains(name));
          CHECK(e.file_size() == was.at(name).size);
          CHECK(std::filesystem::hard_link_count(e.path()) == (copy ? 1U : 2U));
        }
        CHECK(snapshot(fullFolder) == was);
        {
          // What the list of changes since the save tells of the two
          // (changes since save, stage 4; savedSummary): both folders, and
          // a level the two hold under two names once, so the full
          // search's files and what the search made has of its own.
          const SlideSaved told = savedSummary(g.puz, g.pr(), dir.string());
          CHECK(told.folders == savedFolders(g.puz, g.pr(), dir.string()));
          CHECK(told.folders.size() == 2);
          CHECK(told.offloaded == 0);
          std::uint64_t bytes = 0;
          for (const auto& [fileName, file] : was) {
            bytes += file.size;
          }
          for (const auto& e : std::filesystem::directory_iterator(windowFolder)) {
            if (copy || e.path().filename() == "state.bin") {
              bytes += e.file_size();
            }
          }
          CHECK(told.bytes == bytes);
          CHECK(told.depth[0] + told.depth[1] == depth);
          CHECK(told.bothEnds);
        }

        // carried on: its own saved search now, to the path
        SlideSearch rest = windowed(copy);
        levels.watch(rest);
        const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
        REQUIRE(path.has_value());
        CHECK(rest.resumed);
        CHECK(rest.convertedFrom.empty());
        CHECK(rest.outcome == SlideOutcome::Found);
        CHECK(path->getMoves() == moves);
        checkGridPath(g, *path);
        CHECK(rest.visited == fresh.visited);
        CHECK(levels.lines == freshLevels.lines);
        CHECK(foldersIn(dir) ==
              std::set<std::string>{std::filesystem::path(fullFolder).filename().string()});
        CHECK(snapshot(fullFolder) == was);

        // and the saved search that keeps every level is carried on as ever
        SlideSearch kept = keeping();
        kept.workDir = dir.string();
        const std::optional<Separation> keptPath = findSlidePath(g.puz, g.pr(), *g.start, kept);
        REQUIRE(keptPath.has_value());
        CHECK(kept.resumed);
        CHECK(placesAlong(*keptPath) == placesAlong(*whole));
        CHECK(kept.visited == straight.visited);
        CHECK(std::filesystem::is_empty(dir));
      }
    }
  }

  // Made and carried on in one run, not stopped: the same path.
  {
    SlideSearch first = keeping();
    first.workDir = dir.string();
    first.maxDepth = 7;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    SlideSearch rest = windowed(false);
    rest.autosaveEveryLevel = true;
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
    REQUIRE(path.has_value());
    CHECK(rest.convertedFrom == fullFolder);
    CHECK(path->getMoves() == moves);
    CHECK(rest.visited == fresh.visited);
    checkGridPath(g, *path);
    std::filesystem::remove_all(dir);
  }

  // A board with no path: carried on to the end of every arrangement.
  {
    const GridBoard none = swappedBlocks();
    SlideSearch every = keeping();
    CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, every).has_value());
    REQUIRE(every.outcome == SlideOutcome::NoPath);
    SlideSearch first = keeping();
    first.workDir = dir.string();
    first.maxDepth = 4;
    CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, first).has_value());
    REQUIRE(first.saved);
    SlideSearch rest = windowed(false);
    rest.maxDepth = 200;  // (a guard: a window of 3 ends on this board)
    CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, rest).has_value());
    CHECK(rest.outcome == SlideOutcome::NoPath);
    CHECK_FALSE(rest.convertedFrom.empty());
    CHECK(rest.visited == every.visited);
    std::filesystem::remove_all(dir);
  }

  // Refused, with nothing searched or changed. Nothing saved at all:
  {
    std::filesystem::create_directories(dir);
    SlideSearch none = windowed(false);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, none).has_value());
    CHECK(none.outcome == SlideOutcome::Disk);
    CHECK(none.fromSavedRefused);
    CHECK_FALSE(none.savedUnread);
    CHECK(none.visited == 0);
    CHECK(none.error.find("There is no saved search of this start") != std::string::npos);
    CHECK(std::filesystem::is_empty(dir));
  }
  // a saved search that is not one from both ends, or not whole: each kept
  // as it was, and no folder of the window's made
  const auto refused = [&](const std::string& why) {
    INFO(why);
    const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
    SlideSearch s = windowed(false);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK(s.fromSavedRefused);
    CHECK(s.savedUnread);
    CHECK(s.visited == 0);
    CHECK(s.error.find(why) != std::string::npos);
    CHECK(foldersIn(dir) ==
          std::set<std::string>{std::filesystem::path(fullFolder).filename().string()});
    CHECK(snapshot(fullFolder) == was);
    std::filesystem::remove_all(dir);
  };
  {
    // from the start alone (the goal end not begun: the same search's name)
    SlideSearch first = keeping();
    first.workDir = dir.string();
    first.meetFrom = 1000000000;
    first.maxDepth = 5;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    refused("was searched from the start alone");
  }
  {
    // damaged
    SlideSearch first = keeping();
    first.workDir = dir.string();
    first.maxDepth = 5;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    std::ofstream(std::filesystem::path(fullFolder) / "state.bin", std::ios::binary) << "BTSLSV02";
    refused("could not be read");
  }
  {
    // a level of the window gone: the files the state names, the newest
    // level of the start end among them
    SlideSearch first = keeping();
    first.workDir = dir.string();
    first.maxDepth = 6;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(fullFolder, st, true));
    std::filesystem::remove(std::filesystem::path(fullFolder) / st.side[0].cur);
    refused("is missing");
  }

  // Without nested slides the saved search is no search of the window's.
  {
    SlideSearch flat = keeping();
    flat.nested = false;
    flat.workDir = dir.string();
    flat.maxDepth = 3;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, flat).has_value());
    REQUIRE(flat.saved);
    SlideSearch s = windowed(false);
    s.nested = false;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(s.fromSavedRefused);
    CHECK(s.savedUnread);
    CHECK(s.error.find("without nested slides") != std::string::npos);
    CHECK(foldersIn(dir).size() == 1);
    std::filesystem::remove_all(dir);
  }
}


// The path of a search with a window of levels is made of two halves, each
// a search of its own, once the two ends have met. From then on the search
// is saved as the meeting (a state name of its own, and no level: the
// window's levels are deleted), each half's search in a folder of its own,
// and the first half's path beside the meeting once it is made. Stopped in
// the first half or in the second, between two levels, in the middle of
// one or at a save point, the search is carried on in that half: nothing
// of the whole search's levels is searched again, nor the first half once
// it is made, and the path is the one of a run that was never stopped,
// with as many arrangements visited. The board has copies of a piece, and
// both ends come back to arrangements by one-way moves.
TEST_CASE("sliding: a search with a window of levels stopped in a half of its path is carried on there",
          "[sliding][window][resume][parallel]") {
  const ScratchDir scratch("slidehalves");
  const std::filesystem::path dir = scratch.path() / "work";
  // heartBoard(47) settled, its unit pieces copies of one piece
  GridBoard g;
  {
    const GridBoard settled = settledHeartBoard(47);
    g = gridBoardOf(settled.W, settled.H, settled.shapes, settled.places, true);
  }
  auto windowSearch = [&] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    s.window = 3;
    s.workDir = dir.string();
    return s;
  };
  // a search's trace, by whose levels its lines are
  struct Trace {
    std::vector<std::string> lines;
    void watch(SlideSearch& s) {
      s.onLevel = [this](const std::string& line) { lines.push_back(line); };
    }
    [[nodiscard]] std::size_t of(std::string_view half) const {
      return static_cast<std::size_t>(std::count_if(
          lines.begin(), lines.end(), [&](const std::string& l) { return l.starts_with(half); }));
    }
    [[nodiscard]] std::size_t whole() const {
      return lines.size() - of("first half: ") - of("second half: ");
    }
    // the lines up to each level's size (the rest tells times and bytes)
    [[nodiscard]] std::vector<std::string> sizes() const {
      std::vector<std::string> out;
      for (const std::string& line : lines) {
        out.push_back(line.substr(0, line.find(", one-way")));
      }
      return out;
    }
  };

  // never stopped: the path, and nothing left in the work folder
  SlideSearch straight = windowSearch();
  Trace all;
  all.watch(straight);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(path.has_value());
  CHECK(straight.outcome == SlideOutcome::Found);
  CHECK_FALSE(straight.saved);
  REQUIRE(straight.meeting.has_value());
  CHECK(straight.meeting->saved.empty());
  const unsigned int moves = path->getMoves();
  REQUIRE(moves >= 16);
  CHECK(straight.meeting->fromStart + straight.meeting->fromGoal == moves);
  REQUIRE(straight.windowEdgeRepeats > 0);
  REQUIRE(all.whole() > 0);
  // each half some levels deep, so that it can be stopped two levels in
  REQUIRE(all.of("first half: ") >= 4);
  REQUIRE(all.of("second half: ") >= 4);
  checkGridPath(g, *path);
  CHECK(std::filesystem::is_empty(dir));
  {
    // the same path with nothing saved, and as many moves as the search
    // that keeps every level finds
    SlideSearch memory = windowSearch();
    memory.workDir.clear();
    const std::optional<Separation> same = findSlidePath(g.puz, g.pr(), *g.start, memory);
    REQUIRE(same.has_value());
    CHECK(placesAlong(*same) == placesAlong(*path));
    CHECK(memory.visited == straight.visited);
    SlideSearch keeping = nestedSearch(3);
    const std::optional<Separation> kept = findSlidePath(g.puz, g.pr(), *g.start, keeping);
    REQUIRE(kept.has_value());
    CHECK(kept->getMoves() == moves);
  }

  enum class How : std::uint8_t { Pause, MidLevel, SavePoint };
  // A run stopped in `half` once that half has `after` levels: by a pause
  // between two levels, by one in the middle of the next level (in a merge
  // into the visited sets), or at a save point.
  auto stoppedIn = [&](std::string_view half, unsigned int after, How how) {
    StopSource stop;
    StopSource point;
    std::atomic<unsigned int> seen{0};
    SlideSearch first = windowSearch();
    first.stop = stop.token();
    first.savePoint = point.token();
    first.onLevel = [&](const std::string& line) {
      if (!line.starts_with(half) || seen.fetch_add(1) + 1 != after) {
        return;
      }
      if (how == How::Pause) {
        stop.request(StopKind::Pause);
      } else if (how == How::SavePoint) {
        point.request(StopKind::Pause);
      }
    };
    if (how == How::MidLevel) {
      first.onVisitedMerge = [&](std::uint64_t) {
        if (seen.load() >= after) {
          stop.request(StopKind::Pause);
        }
      };
    }
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    CHECK(first.depth == moves);
    CHECK(first.visited < straight.visited);
    // saved: the meeting (a state of its own name and nothing else, the
    // window's levels gone) and the half's search, a folder each, both
    // found as the problem's saved searches
    REQUIRE(first.meeting.has_value());
    const std::filesystem::path meeting = first.meeting->saved;
    REQUIRE(std::filesystem::is_directory(meeting));
    CHECK(meeting.parent_path() == dir);
    CHECK(stateMagic(meeting) == "BTSLSV06");
    CHECK(filesIn(meeting) == 1);
    const std::vector<std::string> folders = savedFolders(g.puz, g.pr(), dir.string());
    CHECK(folders.size() == 2);
    CHECK(filesIn(dir) == 2);
    CHECK(std::ranges::find(folders, meeting.string()) != folders.end());
    for (const std::string& folder : folders) {
      if (folder != meeting.string()) {
        // a search that keeps every level, nested, from both ends
        CHECK(stateMagic(folder) == "BTSLSV02");
      }
    }
  };

  for (const std::string_view half : {"first half: ", "second half: "}) {
    for (const How how : {How::Pause, How::MidLevel, How::SavePoint}) {
      // (early and late in the half for the pause; once for the others)
      for (const unsigned int after : how == How::Pause ? std::vector<unsigned int>{1U, 3U}
                                                        : std::vector<unsigned int>{2U}) {
        INFO("stopped in the " << half << "after " << after << " of its levels, how "
                               << static_cast<int>(how));
        stoppedIn(half, after, how);

        SlideSearch second = windowSearch();
        second.threads = 3;
        Trace rest;
        rest.watch(second);
        bool firstKept = false;
        bool metTold = false;
        second.onLog = [&](LogLevel, const std::string& text) {
          firstKept = firstKept || text.starts_with("The first half of the path was made by an "
                                                    "earlier run");
          metTold = metTold || (text.starts_with("Carried on the saved search in ") &&
                                text.find("its two ends had met") != std::string::npos);
        };
        const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, second);
        REQUIRE(made.has_value());
        CHECK(second.outcome == SlideOutcome::Found);
        CHECK(second.resumed);
        CHECK_FALSE(second.saved);
        CHECK(metTold);
        // the whole search's levels are not searched again, nor the first
        // half once it is made
        CHECK(rest.whole() == 0);
        const bool inSecond = half == "second half: ";
        CHECK(firstKept == inSecond);
        if (inSecond) {
          CHECK(rest.of("first half: ") == 0);
        }
        CHECK(rest.of("second half: ") > 0);
        CHECK(placesAlong(*made) == placesAlong(*path));
        CHECK(second.visited == straight.visited);
        CHECK(second.depth == moves);
        CHECK(second.windowEdgeRepeats == straight.windowEdgeRepeats);
        REQUIRE(second.meeting.has_value());
        CHECK(second.meeting->saved.empty());
        CHECK(std::filesystem::is_empty(dir));
      }
    }
  }

  // Stopped in the first half and again in the second: three runs.
  {
    stoppedIn("first half: ", 2, How::Pause);
    StopSource stop;
    SlideSearch second = windowSearch();
    second.stop = stop.token();
    unsigned int seen = 0;
    second.onLevel = [&](const std::string& line) {
      if (line.starts_with("second half: ") && ++seen == 2) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.resumed);
    CHECK(second.saved);
    CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() == 2);
    SlideSearch third = windowSearch();
    Trace rest;
    rest.watch(third);
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, third);
    REQUIRE(made.has_value());
    CHECK(third.resumed);
    CHECK(rest.whole() == 0);
    CHECK(rest.of("first half: ") == 0);
    CHECK(placesAlong(*made) == placesAlong(*path));
    CHECK(third.visited == straight.visited);
    CHECK(std::filesystem::is_empty(dir));
  }

  // A search that keeps every level takes up neither the meeting nor a
  // half's search, and leaves both where they are; then the search with a
  // window is carried on.
  {
    stoppedIn("first half: ", 2, How::Pause);
    SlideSearch keeping = nestedSearch(3);
    keeping.threads = 2;
    keeping.workDir = dir.string();
    const std::optional<Separation> kept = findSlidePath(g.puz, g.pr(), *g.start, keeping);
    REQUIRE(kept.has_value());
    CHECK_FALSE(keeping.resumed);
    CHECK(kept->getMoves() == moves);
    CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() == 2);
    SlideSearch second = windowSearch();
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, second);
    REQUIRE(made.has_value());
    CHECK(second.resumed);
    CHECK(placesAlong(*made) == placesAlong(*path));
    CHECK(std::filesystem::is_empty(dir));
  }

  // A search that does not carry on throws the meeting and the half's
  // search away and begins at the first move; discardSaved deletes both.
  {
    stoppedIn("second half: ", 2, How::Pause);
    SlideSearch fresh = windowSearch();
    fresh.resume = false;
    Trace rest;
    rest.watch(fresh);
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, fresh);
    REQUIRE(made.has_value());
    CHECK_FALSE(fresh.resumed);
    CHECK(rest.sizes() == all.sizes());
    CHECK(placesAlong(*made) == placesAlong(*path));
    CHECK(fresh.visited == straight.visited);
    CHECK(std::filesystem::is_empty(dir));

    stoppedIn("second half: ", 2, How::Pause);
    discardSaved(g.puz, g.pr(), dir.string());
    CHECK(savedFolders(g.puz, g.pr(), dir.string()).empty());
    CHECK(std::filesystem::is_empty(dir));
  }

  // An abort in a half throws the search away: the half's search and the
  // meeting.
  for (const std::string_view half : {"first half: ", "second half: "}) {
    INFO("aborted in the " << half);
    StopSource stop;
    SlideSearch gone = windowSearch();
    gone.stop = stop.token();
    gone.onLevel = [&](const std::string& line) {
      if (line.starts_with(half)) {
        stop.request(StopKind::Abort);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, gone).has_value());
    CHECK(gone.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(gone.saved);
    CHECK(std::filesystem::is_empty(dir));
  }

  // A meeting saved by the builds whose halves were searched with the
  // whole's settings (BTSLSV04, never released) is taken up as the meeting
  // alone: its first half is not one of these halves, and is searched again.
  {
    stoppedIn("second half: ", 2, How::Pause);
    std::filesystem::path meeting;
    for (const std::string& folder : savedFolders(g.puz, g.pr(), dir.string())) {
      if (stateMagic(folder) == "BTSLSV06") {
        meeting = folder;
      }
    }
    REQUIRE_FALSE(meeting.empty());
    // as those builds wrote it: their signature, and no count of the paths
    // these keep after the first half (both empty here)
    std::string bytes;
    {
      std::ifstream in(meeting / "state.bin", std::ios::binary);
      bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    REQUIRE(bytes.size() > 16);
    REQUIRE(bytes.substr(bytes.size() - 8) == std::string(8, '\0'));
    bytes.resize(bytes.size() - 8);
    bytes[7] = '4';
    std::ofstream(meeting / "state.bin", std::ios::binary | std::ios::trunc) << bytes;
    SlideSearch second = windowSearch();
    Trace rest;
    rest.watch(second);
    bool firstKept = false;
    second.onLog = [&](LogLevel, const std::string& text) {
      firstKept = firstKept || text.starts_with("The first half of the path was made by an "
                                                "earlier run");
    };
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, second);
    REQUIRE(made.has_value());
    CHECK(second.resumed);
    CHECK_FALSE(firstKept);
    CHECK(rest.whole() == 0);
    CHECK(rest.of("first half: ") > 0);
    CHECK(placesAlong(*made) == placesAlong(*path));
    CHECK(std::filesystem::is_empty(dir));
  }

  // Asked for the meeting alone, a search carried on from a saved meeting
  // ends with it at once, and its folder goes.
  {
    stoppedIn("first half: ", 1, How::Pause);
    SlideSearch only = windowSearch();
    only.meetingOnly = true;
    Trace rest;
    rest.watch(only);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, only).has_value());
    CHECK(only.outcome == SlideOutcome::Met);
    CHECK(only.resumed);
    CHECK(rest.lines.empty());
    REQUIRE(only.meeting.has_value());
    CHECK(only.meeting->fromStart == straight.meeting->fromStart);
    CHECK(only.meeting->fromGoal == straight.meeting->fromGoal);
    CHECK(only.meeting->saved.empty());
    // (the half's search stays, for a search that goes on with the halves
    // or for discardSaved)
    CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() == 1);
    discardSaved(g.puz, g.pr(), dir.string());
    CHECK(std::filesystem::is_empty(dir));
  }

  // A half split again (given no room with every level kept: onHalf) and
  // stopped in a half of a half is carried on there too: the half goes on
  // with its window, not searched with every level kept all over again.
  {
    const auto noRoom = [](SlideSearch& half, bool windowed) {
      if (!windowed) {
        half.diskBudget = 1;
      }
    };
    auto splitSearch = [&] {
      SlideSearch s = windowSearch();
      s.memoryLevelBytes = 1;
      s.onHalf = noRoom;
      return s;
    };
    SlideSearch whole = splitSearch();
    Trace levels;
    levels.watch(whole);
    const std::optional<Separation> split = findSlidePath(g.puz, g.pr(), *g.start, whole);
    REQUIRE(split.has_value());
    CHECK(split->getMoves() == moves);
    checkGridPath(g, *split);
    REQUIRE(levels.of("first half: second half: ") > 0);
    CHECK(std::filesystem::is_empty(dir));

    StopSource stop;
    SlideSearch first = splitSearch();
    first.stop = stop.token();
    first.onLevel = [&](const std::string& line) {
      if (line.starts_with("first half: second half: ")) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    // the meetings of the whole search and of its first half, at the least
    CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() >= 2);

    SlideSearch second = splitSearch();
    Trace rest;
    rest.watch(second);
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, second);
    REQUIRE(made.has_value());
    CHECK(second.resumed);
    CHECK(rest.whole() == 0);
    // the first half is searched neither with every level kept again nor
    // with its window (its ends had met), nor is its own first half
    CHECK(rest.of("first half: start level ") == 0);
    CHECK(rest.of("first half: goal level ") == 0);
    CHECK(rest.of("first half: first half: ") == 0);
    CHECK(rest.of("first half: second half: ") > 0);
    CHECK(placesAlong(*made) == placesAlong(*split));
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
}

// The halves of a relaxed search with a window of levels (Efficiency mode's
// settings), which are searched on the board itself, and, where their path
// has more moves than the relaxed puzzle's, the relaxed puzzle's halves too.
// Stopped in any of the four (between two levels, and at a save point), the
// search is carried on there: nothing made before is searched again (the
// first half on the board, the path on the board, the relaxed puzzle's first
// half: each kept in the meeting's state, BTSLSV06), and the path and the
// arrangements visited are those of a run never stopped.
TEST_CASE("sliding: a relaxed search with a window of levels stopped in a half is carried on there",
          "[sliding][cells][relaxed][window][resume][parallel]") {
  const ScratchDir scratch("sliderelaxedhalves");
  const std::filesystem::path dir = scratch.path() / "work";
  // a small "1 to 8 Heart": the relaxed puzzle 14 moves (11 + 3 where its
  // ends meet), the board 15, through the meeting 15 too
  const GridBoard g = miniHeartBoard(20, 4);
  const auto search = [&] {
    SlideSearch s = nestedSearch(6);
    s.threads = 2;
    s.window = 3;
    s.ranked = true;
    s.relaxed = true;
    s.parts = 0;
    s.workDir = dir.string();
    return s;
  };
  const std::vector<std::string> halves = {"first half: ", "second half: ",
                                           "first half in the relaxed puzzle: ",
                                           "second half in the relaxed puzzle: "};
  struct Trace {
    std::vector<std::string> lines;
    void watch(SlideSearch& s) {
      s.onLevel = [this](const std::string& line) { lines.push_back(line); };
    }
    [[nodiscard]] std::size_t of(std::string_view half) const {
      return static_cast<std::size_t>(std::count_if(
          lines.begin(), lines.end(), [&](const std::string& l) { return l.starts_with(half); }));
    }
  };

  SlideSearch straight = search();
  Trace all;
  all.watch(straight);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(path.has_value());
  REQUIRE(straight.relaxedSearch);
  REQUIRE(straight.meeting.has_value());
  CHECK(straight.relaxedMoves == 14);
  CHECK(path->getMoves() == 15);
  CHECK(straight.addedMoves == 1);
  checkGridPath(g, *path);
  for (const std::string& half : halves) {
    INFO(half);
    REQUIRE(all.of(half) >= 2);
  }
  CHECK(std::filesystem::is_empty(dir));

  for (std::size_t h = 0; h < halves.size(); h++) {
    for (const bool savePoint : {false, true}) {
      INFO("stopped in the " << halves[h] << (savePoint ? "at a save point" : "by a pause"));
      StopSource stop;
      SlideSearch first = search();
      if (savePoint) {
        first.savePoint = stop.token();
      } else {
        first.stop = stop.token();
      }
      std::atomic<unsigned int> seen{0};
      first.onLevel = [&](const std::string& line) {
        if (line.starts_with(halves[h]) && seen.fetch_add(1) == 0) {
          stop.request(StopKind::Pause);
        }
      };
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.outcome == SlideOutcome::Stopped);
      CHECK(first.saved);
      REQUIRE(first.meeting.has_value());
      const std::filesystem::path meeting = first.meeting->saved;
      CHECK(stateMagic(meeting) == "BTSLSV06");
      CHECK(filesIn(meeting) == 1);
      // the meeting and the half's own search
      CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() == 2);

      SlideSearch second = search();
      second.threads = 3;
      Trace rest;
      rest.watch(second);
      const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, second);
      REQUIRE(made.has_value());
      CHECK(second.outcome == SlideOutcome::Found);
      CHECK(second.resumed);
      CHECK_FALSE(second.saved);
      // the halves before the one stopped in are not searched again
      for (std::size_t before = 0; before < h; before++) {
        CHECK(rest.of(halves[before]) == 0);
      }
      CHECK(rest.of(halves[h]) > 0);
      CHECK(placesAlong(*made) == placesAlong(*path));
      CHECK(second.visited == straight.visited);
      CHECK(second.relaxedMoves == straight.relaxedMoves);
      CHECK(second.addedMoves == straight.addedMoves);
      CHECK(std::filesystem::is_empty(dir));
    }
  }

  // A relaxed puzzle's half that outgrows its room (no disk for it: onHalf)
  // is not split: the path searched on the board is kept, and what the half
  // saved goes.
  {
    SlideSearch s = search();
    s.memoryLevelBytes = 1;
    s.onHalf = [](SlideSearch& half, bool) {
      if (half.relaxed) {
        half.diskBudget = 1;
      }
    };
    bool kept = false;
    s.onLog = [&](LogLevel, const std::string& text) {
      kept = kept || text.find("ran out of the disk it may fill: the path searched on the board "
                               "is kept") != std::string::npos;
    };
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, s);
    REQUIRE(made.has_value());
    CHECK(kept);
    CHECK(s.outcome == SlideOutcome::Found);
    CHECK_FALSE(s.saved);
    CHECK(s.error.empty());
    CHECK(made->getMoves() == 15);
    CHECK(s.relaxedMoves == 14);
    CHECK(s.addedMoves == 1);
    checkGridPath(g, *made);
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
}

namespace {

// The board of the case above: heartBoard(47) settled, its unit pieces
// copies of one piece; both ends come back to arrangements by one-way moves.
GridBoard halvesBoard() {
  const GridBoard settled = settledHeartBoard(47);
  return gridBoardOf(settled.W, settled.H, settled.shapes, settled.places, true);
}

// A search of it with a window of 3, saved in `dir`.
SlideSearch halvesSearch(const std::filesystem::path& dir) {
  SlideSearch s = nestedSearch(3);
  s.threads = 2;
  s.window = 3;
  s.workDir = dir.string();
  return s;
}

std::string bytesOfFile(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A search's trace: how many of its lines are of the whole search's levels
// (not of a half's).
std::size_t wholeLevels(const std::vector<std::string>& lines) {
  return static_cast<std::size_t>(std::count_if(lines.begin(), lines.end(), [](const auto& l) {
    return !l.starts_with("first half: ") && !l.starts_with("second half: ");
  }));
}

}  // namespace

#ifndef _WIN32
// A meeting whose state cannot be written never costs the last good save
// (decision 0040): the search's folder stays as the autosave before the
// meeting left it, state.bin and every file it names, the halves are
// searched all the same, and a run carried on after a stop in a half meets
// again, saves the meeting then, and finishes with the same path. The
// folder goes once the path is whole. (Before, the folder went with the
// failed write: the next run began at the first move.)
TEST_CASE("sliding: a meeting that cannot be saved leaves the last good save",
          "[sliding][window][resume][parallel]") {
  const ScratchDir scratch("slidemeetfull");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = halvesBoard();
  SlideSearch straight = halvesSearch(dir);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(path.has_value());
  REQUIRE(straight.meeting.has_value());
  const unsigned int moves = path->getMoves();
  REQUIRE(std::filesystem::is_empty(dir));

  for (const bool stopInHalf : {false, true}) {
    INFO((stopInHalf ? "stopped in the first half" : "never stopped"));
    // Saved after every level as it runs; as the level where the ends meet
    // is done (onDepth, before the meeting is written), every write fails
    // (files may hold 16 bytes, fewer than any state.bin), until the first
    // half is set up.
    std::optional<test::FileSizeLimit> full;
    std::string lastGood;
    std::filesystem::path folder;
    StopSource stop;
    std::vector<LogLine> told;
    SlideSearch first = halvesSearch(dir);
    first.autosaveFloorSeconds = 0;
    first.autosaveEveryLevel = true;
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at == moves && !full) {
        const std::vector<std::string> saved = savedFolders(g.puz, g.pr(), dir.string());
        if (saved.size() == 1) {
          folder = saved.front();
          lastGood = bytesOfFile(folder / "state.bin");
        }
        full.emplace(16);
      }
    };
    first.onHalf = [&](SlideSearch&, bool) { full.reset(); };
    unsigned int halfLevels = 0;
    first.onLevel = [&](const std::string& line) {
      if (stopInHalf && line.starts_with("first half: ") && ++halfLevels == 2) {
        stop.request(StopKind::Pause);
      }
    };
    first.onLog = [&told](LogLevel level, const std::string& text) {
      told.push_back(LogLine{level, text});
    };
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, first);
    full.reset();
    REQUIRE_FALSE(lastGood.empty());
    CHECK(lastGood.substr(0, 8) == "BTSLSV03");
    CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
      return l.level == LogLevel::Warning &&
             l.text.find("met at could not be saved") != std::string::npos &&
             l.text.find("stays as it was last saved while it ran") != std::string::npos;
    }));
    REQUIRE(first.meeting.has_value());
    CHECK(first.meeting->saved.empty());
    if (!stopInHalf) {
      // the halves searched all the same, and the folder gone with the path
      REQUIRE(made.has_value());
      CHECK(first.outcome == SlideOutcome::Found);
      CHECK(placesAlong(*made) == placesAlong(*path));
      CHECK(first.meeting->lastSave.empty());
      CHECK(std::filesystem::is_empty(dir));
      continue;
    }
    CHECK_FALSE(made.has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    CHECK(first.meeting->lastSave == folder.string());
    // the last good save as it was, beside the first half's search
    CHECK(bytesOfFile(folder / "state.bin") == lastGood);
    CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() == 2);

    // carried on: the ends meet again, and the path is the same
    SlideSearch second = halvesSearch(dir);
    second.threads = 3;
    std::vector<std::string> lines;
    second.onLevel = [&lines](const std::string& line) { lines.push_back(line); };
    bool metAgain = false;
    second.onLog = [&metAgain](LogLevel, const std::string& text) {
      metAgain = metAgain || text.starts_with("The two ends of the search met");
    };
    const std::optional<Separation> rest = findSlidePath(g.puz, g.pr(), *g.start, second);
    REQUIRE(rest.has_value());
    CHECK(second.resumed);
    CHECK(metAgain);
    // (from the last save on, the level where the ends meet alone, which
    // tells no trace line)
    CHECK(wholeLevels(lines) == 0);
    CHECK(placesAlong(*rest) == placesAlong(*path));
    CHECK(second.visited == straight.visited);
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
}
#endif

// A saved meeting is taken up only as what this search would have written:
// a piece at a place its tables do not know or on another piece, copies
// that are not this search's, or depths the arrangement cannot have, and
// the saved search is not carried on: it is kept as it is, as one that
// cannot be read is (decision 0041), and nothing is searched. Depths that
// pass those checks and are still wrong are found by the half of the path
// that comes to another number of moves.
TEST_CASE("sliding: a saved meeting that is not this search's is kept, and nothing is searched",
          "[sliding][window][resume][parallel]") {
  const ScratchDir scratch("slidemeetbad");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = halvesBoard();
  SlideSearch straight = halvesSearch(dir);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(path.has_value());
  REQUIRE(straight.meeting.has_value());
  const SlideMeeting met = *straight.meeting;
  REQUIRE(met.fromStart >= 2);
  REQUIRE(met.fromGoal >= 2);

  // a run stopped in the first half: the meeting saved; its folder
  const auto savedMeeting = [&] {
    StopSource stop;
    SlideSearch first = halvesSearch(dir);
    first.stop = stop.token();
    first.onLevel = [&](const std::string& line) {
      if (line.starts_with("first half: ")) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    REQUIRE(first.meeting.has_value());
    REQUIRE_FALSE(first.meeting->saved.empty());
    return std::filesystem::path(first.meeting->saved);
  };

  enum class Bad : std::uint8_t { OnAnother, OffTray, Copies, NoMove, Shifted };
  for (const Bad bad : {Bad::OnAnother, Bad::OffTray, Bad::Copies, Bad::NoMove, Bad::Shifted}) {
    INFO("damaged " << static_cast<int>(bad));
    const std::filesystem::path folder = savedMeeting();
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(folder, st, true));
    REQUIRE(st.met);
    switch (bad) {
      case Bad::OnAnother:
        st.meeting.places[0].x = st.meeting.places[1].x;
        st.meeting.places[0].y = st.meeting.places[1].y;
        st.meeting.places[0].z = st.meeting.places[1].z;
        break;
      case Bad::OffTray:
        st.meeting.places[0].x += 1000;
        break;
      case Bad::Copies: {
        // a copy told apart from the piece it is kept as one with
        bool told = false;
        for (unsigned int i = 0; i < st.alike.size() && !told; i++) {
          if (st.alike[i] != i) {
            st.alike[i] = i;
            told = true;
          }
        }
        REQUIRE(told);
        break;
      }
      case Bad::NoMove:
        st.side[0].depth = 0;
        break;
      case Bad::Shifted:
        st.side[0].depth++;
        st.side[1].depth--;
        break;
    }
    REQUIRE(sliding::detail::writeState(folder, st));
    const std::string damaged = bytesOfFile(folder / "state.bin");

    SlideSearch second = halvesSearch(dir);
    std::vector<std::string> lines;
    second.onLevel = [&lines](const std::string& line) { lines.push_back(line); };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
    CHECK(second.outcome == SlideOutcome::Disk);
    CHECK(second.savedUnread);
    CHECK(second.error.find("could not be carried on") != std::string::npos);
    CHECK(second.error.find("It is kept as it is.") != std::string::npos);
    // kept as it is
    CHECK(bytesOfFile(folder / "state.bin") == damaged);
    CHECK(wholeLevels(lines) == 0);
    if (bad == Bad::Shifted) {
      // the first half searched (it comes to its own number of moves)
      CHECK(second.error.find("as its state says") != std::string::npos);
    } else {
      CHECK(lines.empty());
    }
    discardSaved(g.puz, g.pr(), dir.string());
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
}

// A half that outgrows its room with every level kept and goes on with a
// window is marked so in the meeting's folder before what it saved is
// deleted: a run that ends before the half with a window saved anything
// (the program killed) leaves the next run to search that half with its
// window at once, not with every level kept all over again.
TEST_CASE("sliding: a half that went on with a window is carried on so before it saved anything",
          "[sliding][window][resume][parallel]") {
  const ScratchDir scratch("slidehalfmark");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = halvesBoard();
  // every half that keeps its levels given no room
  const auto splitSearch = [&] {
    SlideSearch s = halvesSearch(dir);
    s.memoryLevelBytes = 1;
    return s;
  };
  SlideSearch whole = halvesSearch(dir);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, whole);
  REQUIRE(path.has_value());
  REQUIRE(std::filesystem::is_empty(dir));

  // The first half outgrows its room, and its search with a window ends
  // before it saves anything: it saves nowhere and stops at once.
  StopSource stopped;
  stopped.request(StopKind::Pause);
  bool cutShort = false;
  SlideSearch first = splitSearch();
  first.onHalf = [&](SlideSearch& half, bool windowed) {
    if (!windowed) {
      half.diskBudget = 1;
    } else if (!cutShort) {
      cutShort = true;
      half.workDir.clear();
      half.stop = stopped.token();
    }
  };
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
  REQUIRE(cutShort);
  REQUIRE(first.outcome == SlideOutcome::Stopped);
  REQUIRE(first.meeting.has_value());
  const std::filesystem::path meeting = first.meeting->saved;
  REQUIRE_FALSE(meeting.empty());
  CHECK(std::filesystem::exists(meeting / "first-half.windowed"));
  // nothing saved of the first half's searches
  CHECK(savedFolders(g.puz, g.pr(), dir.string()).size() == 1);

  // carried on: the first half goes on with its window at once
  std::vector<bool> halves;
  SlideSearch second = splitSearch();
  second.onHalf = [&](SlideSearch& half, bool windowed) {
    halves.push_back(windowed);
    if (!windowed) {
      half.diskBudget = 1;
    }
  };
  const std::optional<Separation> rest = findSlidePath(g.puz, g.pr(), *g.start, second);
  REQUIRE(rest.has_value());
  CHECK(second.resumed);
  REQUIRE_FALSE(halves.empty());
  CHECK(halves.front());
  CHECK(rest->getMoves() == path->getMoves());
  checkGridPath(g, *rest);
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

// The Solver's run of a long search with nested slides from both ends: its
// levels on disk, saved now and then as it goes (autosave), at save points
// (the crash journal's) and when paused in the middle of a level, stopped
// when it fills its disk budget and carried on with a larger one, again
// and again. Every run carries the saved search on, never deeper than the
// path, and the path is the one a search with no stops finds.
TEST_CASE("sliding: a search from both ends with nested slides is carried on past its disk budget",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidebudget");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledBoard(37);

  // levels in memory up to `memory` bytes; autosaved after every level or,
  // with `autosave` off, at the stops alone
  auto carriedOn = [&](std::uint64_t memory, bool autosave) {
    INFO("memory " << memory << ", autosave " << autosave);
    auto runSearch = [&] {
      SlideSearch s = nestedSearch(3);
      s.threads = 2;
      s.workDir = dir.string();
      s.memoryLevelBytes = memory;
      s.autosave = autosave;
      s.autosaveFloorSeconds = 0;
      return s;
    };
    bool fromGoal = false;
    SlideSearch straight = runSearch();
    const std::optional<Separation> whole = searched(g, straight, fromGoal);
    REQUIRE(whole.has_value());
    REQUIRE(fromGoal);
    const unsigned int moves = whole->getMoves();
    REQUIRE(moves >= 14);
    CHECK(std::filesystem::is_empty(dir));
    if (straight.diskBytes == 0) {
      return;  // all of it in memory: no disk budget to reach
    }

    const std::uint64_t step = std::max<std::uint64_t>(straight.diskBytes / 16, 1);
    std::uint64_t budget = step;
    std::uint64_t depth = 0;
    unsigned int diskStops = 0;
    bool pointNext = false;
    bool sawPicking = false;
    std::optional<Separation> path;
    for (unsigned int runs = 1;; runs++) {
      INFO("run " << runs << ", disk budget " << budget << " of " << straight.diskBytes);
      REQUIRE(runs < 200);
      SlideSearch s = runSearch();
      s.diskBudget = budget;
      std::vector<LogLine> told;
      // taking the saved search up is told while it lasts (pickingUpSince): on
      // from its state read (still on when the visited sets are back), off
      // before the search says it was carried on
      std::atomic<std::int64_t> picking{0};
      s.pickingUpSince = &picking;
      s.onLog = [&](LogLevel level, const std::string& text) {
        if (text.starts_with("The visited sets of the saved search were read back in ")) {
          // since a moment ago, by the clock its time is told on
          CHECK(picking.load() != 0);
          CHECK(picking.load() <= slideClockMs());
          sawPicking = true;
        }
        if (text.starts_with("Carried on the saved search in ")) {
          CHECK(picking.load() == 0);
        }
        // a debug log's lines aside (the debug log's own test has those),
        // and the key the search runs in, told before each run
        if (level != LogLevel::Debug && !text.starts_with("The slide search runs ")) {
          told.push_back(LogLine{level, text});
        }
      };
      // after a disk stop, the run carried on with room for more stops at
      // a save point (the crash journal's) before the budget is reached
      StopSource point;
      if (pointNext) {
        point.request(StopKind::Pause);
        s.savePoint = point.token();
      }
      pointNext = false;
      // every third run paused in the middle of a level (Pause, File ▸ Save)
      StopSource pause;
      std::atomic<std::uint64_t> progress{0};
      std::atomic<bool> done{false};
      std::thread watcher;
      if (runs % 3 == 0) {
        s.stop = pause.token();
        s.progress = &progress;
        const std::uint64_t after = std::max<std::uint64_t>(straight.visited / 40, 1);
        watcher = std::thread([&, after] {
          while (!done.load()) {
            if (progress.load() >= after) {
              pause.request(StopKind::Pause);
              return;
            }
            std::this_thread::yield();
          }
        });
      }
      path = searched(g, s, fromGoal);
      done.store(true);
      if (watcher.joinable()) {
        watcher.join();
      }
      if (runs > 1) {
        CHECK(s.resumed);
        // the log tells how deep each end was carried on from
        REQUIRE_FALSE(told.empty());
        CHECK(told.front().level == LogLevel::Info);
        CHECK(told.front().text.starts_with("Carried on the saved search in "));
        // and what taking it up cost; a level that waited to go into the
        // visited sets is no part of that: it goes in beside the first move
        CHECK(told.front().text.find(" Taken up in ") != std::string::npos);
        CHECK(told.front().text.find(" s for the visited sets.") != std::string::npos);
        CHECK((told.front().text.ends_with(" s for the visited sets.") ||
               told.front().text.find(" What waited to go into them goes in beside the first "
                                      "move (the ") != std::string::npos));
      }
      CHECK(picking.load() == 0);
      // both ends together never deeper than the path
      CHECK(s.depth <= moves);
      CHECK(s.depth >= depth);
      depth = s.depth;
      if (path.has_value()) {
        CHECK(s.outcome == SlideOutcome::Found);
        CHECK(s.visited == straight.visited);
        break;
      }
      REQUIRE(s.saved);
      if (s.outcome == SlideOutcome::Disk) {
        CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
          return l.level == LogLevel::Warning && l.text.find("The search is saved") != std::string::npos;
        }));
        diskStops++;
        budget += 2 * step;
        pointNext = true;
      } else {
        REQUIRE(s.outcome == SlideOutcome::Stopped);
      }
    }
    CHECK(diskStops >= 3);
    CHECK(sawPicking);
    CHECK(path->getMoves() == moves);
    checkGridPath(g, *path);
    CHECK(std::filesystem::is_empty(dir));
  };
  for (const std::uint64_t memory : {1ULL, 512ULL}) {
    carriedOn(memory, true);
    carriedOn(memory, false);
  }
  std::filesystem::remove_all(dir);
}

// A saved search that cannot be carried on (a file of one of its levels
// damaged or gone) is kept as it is, every file of it, and nothing is
// searched: a saved search is days of work, and what could not be read now
// may be read later (decision 0041). With the file back the search is
// carried on; a search that does not carry on throws the saved one away and
// finds the path a search with no stops finds.
TEST_CASE("sliding: a saved search with a damaged level is kept, and nothing is searched",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidedamaged");
  const std::filesystem::path dir = scratch.path() / "work";
  const ScratchDir spareScratch("slidedamaged-spare");
  const std::filesystem::path spareDir = spareScratch.path() / "work";
  std::filesystem::remove_all(dir);
  std::filesystem::remove_all(spareDir);
  std::filesystem::create_directories(spareDir);
  const std::filesystem::path spare = spareDir / "spare.keys";
  auto runSearch = [&] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    s.workDir = dir.string();
    s.memoryLevelBytes = 1;
    return s;
  };
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch straight = runSearch();
  const std::optional<Separation> whole = searched(g, straight, fromGoal);
  REQUIRE(whole.has_value());
  REQUIRE(fromGoal);
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= 14);

  // stopped 10 moves deep (both ends together), saved
  auto stopped = [&] {
    StopSource stop;
    SlideSearch first = runSearch();
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at >= 10) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    REQUIRE(first.saved);
  };
  auto levelFiles = [&] {
    std::vector<std::filesystem::path> files;
    for (const auto& folder : std::filesystem::directory_iterator(dir)) {
      for (const auto& e : std::filesystem::directory_iterator(folder.path())) {
        if (e.path().extension() == ".keys") {
          files.push_back(e.path());
        }
      }
    }
    std::sort(files.begin(), files.end());
    return files;
  };
  // every file of the saved search, with its size
  auto listing = [&] {
    std::map<std::string, std::uintmax_t> files;
    for (const auto& folder : std::filesystem::directory_iterator(dir)) {
      for (const auto& e : std::filesystem::directory_iterator(folder.path())) {
        files[e.path().filename().string()] = e.file_size();
      }
    }
    return files;
  };

  stopped();
  const std::size_t count = levelFiles().size();
  REQUIRE(count >= 10);
  // every other file: the ends' newest levels, their kept levels and the
  // visited sets are among them
  unsigned int tried = 0;
  for (std::size_t i = 0; i < count; i += 2, tried++) {
    stopped();
    const std::vector<std::filesystem::path> files = levelFiles();
    REQUIRE(files.size() == count);
    const std::string name = files[i].filename().string();
    const bool gone = tried % 2 == 1;
    INFO((gone ? "gone: " : "cut short: ") << name);
    std::filesystem::copy_file(files[i], spare, std::filesystem::copy_options::overwrite_existing);
    if (gone) {
      std::filesystem::remove(files[i]);
    } else {
      std::filesystem::resize_file(files[i], std::filesystem::file_size(files[i]) / 2);
    }
    const std::map<std::string, std::uintmax_t> before = listing();
    // twice: the second try finds what the first found, and leaves it too
    for (int again = 0; again < 2; again++) {
      SlideSearch on = runSearch();
      std::vector<LogLine> told;
      on.onLog = [&told](LogLevel level, const std::string& text) {
        // a debug log's lines aside (what state.bin names comes first), and
        // the key the search runs in, told before it
        if (level != LogLevel::Debug && !text.starts_with("The slide search runs ")) {
          told.push_back(LogLine{level, text});
        }
      };
      const std::optional<Separation> path = searched(g, on, fromGoal);
      CHECK_FALSE(path.has_value());
      CHECK(on.outcome == SlideOutcome::Disk);
      CHECK(on.savedUnread);
      CHECK_FALSE(on.saved);
      CHECK_FALSE(on.resumed);
      CHECK_FALSE(on.diskHeldToFree);
      // the error tells which file and what is wrong with it, and that
      // the saved search is still there
      CHECK(on.error.find("could not be carried on") != std::string::npos);
      CHECK(on.error.find(name) != std::string::npos);
      CHECK(on.error.find(gone ? "is missing" : "is not a whole level file") !=
            std::string::npos);
      CHECK(on.error.find("It is kept as it is.") != std::string::npos);
      REQUIRE_FALSE(told.empty());
      CHECK(told.front().level == LogLevel::Error);
      CHECK(told.front().text == on.error);
      CHECK(listing() == before);
    }
    if (tried % 4 < 2) {
      // the file is back (a drive that had dropped out): carried on
      std::filesystem::copy_file(spare, files[i],
                                 std::filesystem::copy_options::overwrite_existing);
      SlideSearch back = runSearch();
      const std::optional<Separation> path = searched(g, back, fromGoal);
      REQUIRE(path.has_value());
      CHECK(back.resumed);
      CHECK_FALSE(back.savedUnread);
      CHECK(path->getMoves() == moves);
      checkGridPath(g, *path);
    } else {
      // a search that does not carry on throws the saved one away
      SlideSearch fresh = runSearch();
      fresh.resume = false;
      const std::optional<Separation> path = searched(g, fresh, fromGoal);
      REQUIRE(path.has_value());
      CHECK_FALSE(fresh.resumed);
      CHECK(path->getMoves() == moves);
      checkGridPath(g, *path);
      CHECK(fresh.visited == straight.visited);
    }
    CHECK(std::filesystem::is_empty(dir));
  }
  CHECK(tried >= 5);

  // A folder with files and no state is no saved search (a search that
  // was killed before it ever saved): cleared, and searched from the start.
  {
    stopped();
    const std::filesystem::path folder = levelFiles().front().parent_path();
    std::filesystem::remove(folder / "state.bin");
    SlideSearch on = runSearch();
    std::vector<LogLine> told;
    on.onLog = [&told](LogLevel level, const std::string& text) {
      told.push_back(LogLine{level, text});
    };
    const std::optional<Separation> path = searched(g, on, fromGoal);
    REQUIRE(path.has_value());
    CHECK_FALSE(on.resumed);
    CHECK_FALSE(on.savedUnread);
    CHECK(path->getMoves() == moves);
    CHECK(on.visited == straight.visited);
    CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
      return l.level == LogLevel::Info &&
             l.text.find("holds no saved search") != std::string::npos;
    }));
    CHECK(std::filesystem::is_empty(dir));
  }
  // A state that is there and cannot be read is a saved search still.
  {
    stopped();
    const std::filesystem::path folder = levelFiles().front().parent_path();
    std::filesystem::resize_file(folder / "state.bin", 5);
    const std::map<std::string, std::uintmax_t> before = listing();
    SlideSearch on = runSearch();
    CHECK_FALSE(searched(g, on, fromGoal).has_value());
    CHECK(on.outcome == SlideOutcome::Disk);
    CHECK(on.savedUnread);
    CHECK(on.error.find("state.bin") != std::string::npos);
    CHECK(listing() == before);
    SlideSearch fresh = runSearch();
    fresh.resume = false;
    const std::optional<Separation> path = searched(g, fresh, fromGoal);
    REQUIRE(path.has_value());
    CHECK(path->getMoves() == moves);
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
  std::filesystem::remove_all(spareDir);
}

// A debug log (the app's Settings ▸ General): a line for each level done,
// how deep both ends are and the disk; each save, with the files the state
// names; the saved search read back, what its state.bin names.
TEST_CASE("sliding: the debug log tells each level, each save and the search read back",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidedebuglog");
  const std::filesystem::path dir = scratch.path() / "work";
  auto runSearch = [&](std::vector<LogLine>& told) {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    s.workDir = dir.string();
    s.memoryLevelBytes = 1;
    s.onLog = [&told](LogLevel level, const std::string& text) {
      told.push_back(LogLine{level, text});
    };
    return s;
  };
  auto debugWith = [](const std::vector<LogLine>& told, const std::string& text) {
    return static_cast<std::size_t>(std::count_if(told.begin(), told.end(), [&](const LogLine& l) {
      return l.level == LogLevel::Debug && l.text.find(text) != std::string::npos;
    }));
  };
  const GridBoard g = settledBoard(37);
  std::vector<LogLine> firstTold;
  StopSource stop;
  SlideSearch first = runSearch(firstTold);
  first.stop = stop.token();
  std::uint64_t levels = 0;
  first.onDepth = [&](std::uint64_t at) {
    levels = at;
    if (at >= 10) {
      stop.request(StopKind::Pause);
    }
  };
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
  REQUIRE(first.saved);
  // a line for each level done: both ends' depths, the disk against its budget
  CHECK(debugWith(firstTold, " moves deep (the ") == levels);
  CHECK(debugWith(firstTold, "in all): the level has ") == levels);
  CHECK(debugWith(firstTold, "The disk the search may take in ") == 1);
  // the save, with the files its state names
  CHECK(debugWith(firstTold, "Saved the search's state in ") >= 1);
  CHECK(debugWith(firstTold, ".keys") >= 1);

  std::vector<LogLine> told;
  bool fromGoal = false;
  SlideSearch on = runSearch(told);
  CHECK(searched(g, on, fromGoal).has_value());
  CHECK(on.resumed);
  REQUIRE_FALSE(told.empty());
  // the key the search runs in; then what state.bin names, before the
  // search is carried on
  REQUIRE(told.size() >= 2);
  CHECK(told[0].level == LogLevel::Info);
  CHECK(told[0].text.starts_with("The slide search runs in 64-bit keys (its arrangements take "));
  CHECK(told[0].text.find("the narrowest key") != std::string::npos);
  CHECK(told[1].level == LogLevel::Debug);
  CHECK(told[1].text.find("Reading the saved search in ") != std::string::npos);
  CHECK(told[1].text.find("the start end ") != std::string::npos);
  CHECK(told[1].text.find(" arrangements visited, interval ") != std::string::npos);
  CHECK(debugWith(told, " moves deep (the ") >= 1);
  std::filesystem::remove_all(dir);
}

// What the Solver asks before Continue (decision 0033): a search saved with
// the stops of a cell as one goes on from the start alone, and where a new
// search would go from both ends that is worth saying.
TEST_CASE("sliding: a search saved from the start alone is told where both ends would do",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidealone");
  const std::filesystem::path dir = scratch.path() / "work";
  auto gridSearch = [] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    return s;
  };
  // stopped `depth` moves deep and saved
  auto stopped = [&](const GridBoard& b, SlideSearch first, std::uint64_t depth) {
    StopSource stop;
    first.workDir = dir.string();
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at >= depth) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(b.puz, b.pr(), *b.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    REQUIRE(first.saved);
    return first;
  };
  auto alone = [&](const GridBoard& b, SlideSearch s) {
    s.workDir = dir.string();
    return savedFromStartAlone(b.puz, b.pr(), *b.start, s);
  };
  auto discard = [&](const GridBoard& b) {
    discardSaved(b.puz, b.pr(), dir.string());
    CHECK(std::filesystem::is_empty(dir));
  };

  GridBoard g = settledBoard(37);
  // nothing saved; saved from both ends, as this build saves it
  CHECK_FALSE(alone(g, gridSearch()));
  CHECK_FALSE(stopped(g, gridSearch(), 3).looseStops);
  CHECK_FALSE(alone(g, gridSearch()));
  discard(g);

  // Saved from the start alone with the stops of a cell as one, as the
  // builds before the two ends saved it: with codes for the stops only
  // (decision 0032's) and for every position (v1.8.1's).
  for (const bool plain : {false, true}) {
    INFO("plain keys " << plain);
    SlideSearch first = gridSearch();
    first.oneEnd = true;
    first.plainKeys = plain;
    CHECK(stopped(g, first, 3).looseStops);
    CHECK(alone(g, gridSearch()));
    // not for a search that would go from the start alone anyway, or that
    // is not this saved one
    SlideSearch other = gridSearch();
    other.oneEnd = true;
    CHECK_FALSE(alone(g, other));
    other = gridSearch();
    other.gridStopsApart = true;
    CHECK_FALSE(alone(g, other));
    other = gridSearch();
    other.partialNested = true;
    CHECK_FALSE(alone(g, other));
    other = gridSearch();
    other.nested = false;
    CHECK_FALSE(alone(g, other));
    other = gridSearch();
    other.grid = 0;
    CHECK_FALSE(alone(g, other));
    other = gridSearch();
    other.resume = false;
    CHECK_FALSE(alone(g, other));
    other = gridSearch();
    other.workDir = (dir / "elsewhere").string();
    CHECK_FALSE(savedFromStartAlone(g.puz, g.pr(), *g.start, other));

    // the paused solve's question: of the starts it keeps for its next run
    SlidingOptions options;
    options.nested = true;
    options.grid = 3;
    options.workDir = dir.string();
    Problem& pr = g.puz.getProblem(0);
    CHECK_FALSE(pendingFromStartAlone(g.puz, pr, options));
    pr.addPending(PendingAssembly{*g.start, false, 0, 0});
    CHECK(pendingFromStartAlone(g.puz, pr, options));
    options.oneEnd = true;
    CHECK_FALSE(pendingFromStartAlone(g.puz, pr, options));
    (void)pr.takePending();

    // asking changed nothing: it is carried on as it was begun, to the
    // moves of the search from both ends
    bool fromGoal = false;
    SlideSearch whole = gridSearch();
    const std::optional<Separation> both = searched(g, whole, fromGoal);
    REQUIRE(both.has_value());
    SlideSearch on = gridSearch();
    on.workDir = dir.string();
    const std::optional<Separation> rest = searched(g, on, fromGoal);
    REQUIRE(rest.has_value());
    CHECK(on.resumed);
    CHECK(on.looseStops);
    CHECK_FALSE(fromGoal);
    CHECK(rest->getMoves() == both->getMoves());
    CHECK(std::filesystem::is_empty(dir));
    CHECK_FALSE(alone(g, gridSearch()));
  }

  // saved from the start alone with the stops apart: carried on, it takes
  // up the goal end
  SlideSearch apart = gridSearch();
  apart.oneEnd = true;
  apart.gridStopsApart = true;
  CHECK_FALSE(stopped(g, apart, 3).looseStops);
  CHECK_FALSE(alone(g, gridSearch()));
  discard(g);

  // a piece that may end anywhere: searched from the start alone, saved or
  // not
  const GridBoard many = cupsAndUnits(true);
  CHECK(stopped(many, gridSearch(), 1).looseStops);
  CHECK_FALSE(alone(many, gridSearch()));
  discard(many);
  std::filesystem::remove_all(dir);
}

// A search with packed keys, or in a key wider than 128 bits, is saved and
// carried on as any other; a search with other keys does not take it up.
TEST_CASE("sliding: a stopped search with packed or wide keys is saved and carried on",
          "[sliding][resume][parallel]") {
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  const std::pair<SlidePacking, unsigned int> forms[] = {
      {SlidePacking::Always, 0},
      {SlidePacking::Never, 256},
      {SlidePacking::Auto, 192},
  };
  for (const auto& [packing, bits] : forms) {
    INFO("bits " << bits);
    const ScratchDir scratch("slidekeys");
    const std::filesystem::path dir = scratch.path() / "work";
    SlideSearch form;
    form.packing = packing;
    form.minKeyBits = bits;
    form.threads = 2;

    SlideSearch straight = form;
    const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
    REQUIRE(whole.has_value());
    CHECK(straight.packedKeys == (packing != SlidePacking::Never));

    // stopped once it has visited a few thousand arrangements
    StopSource stop;
    std::atomic<std::uint64_t> progress{0};
    SlideSearch first = form;
    first.workDir = dir.string();
    first.progress = &progress;
    first.stop = stop.token();
    std::atomic<bool> done{false};
    std::thread watcher([&] {
      while (!done.load()) {
        if (progress.load() >= 4000) {
          stop.request(StopKind::Pause);
          return;
        }
        std::this_thread::yield();
      }
    });
    CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
    done.store(true);
    watcher.join();
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    CHECK(first.visited < straight.visited);

    // a search with a code for each piece in the narrow key is another search
    SlideSearch other;
    other.workDir = dir.string();
    REQUIRE(findSlidePath(f.puz, f.pr(), *f.start, other).has_value());
    CHECK_FALSE(other.resumed);
    CHECK(savedFolders(f.puz, f.pr(), dir.string()).size() == 1);

    SlideSearch second = form;
    second.threads = 3;
    second.workDir = dir.string();
    const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
    REQUIRE(rest.has_value());
    CHECK(second.resumed);
    CHECK(second.outcome == SlideOutcome::Found);
    CHECK(rest->getMoves() == 81);
    CHECK(placesAlong(*rest) == placesAlong(*whole));
    CHECK(second.visited == straight.visited);
    CHECK(second.keyWidth == straight.keyWidth);
    CHECK(second.packedKeys == straight.packedKeys);
    CHECK(std::filesystem::is_empty(dir));
    std::filesystem::remove_all(dir);
  }
}

#ifdef __SIZEOF_INT128__
namespace {

// A key set's file of this version written again as the versions up to 1.9
// wrote theirs.
template <class Key>
void asOlderVersion(const std::filesystem::path& p) {
  std::vector<Key> keys;
  {
    levels::KeySet<Key> set;
    REQUIRE(set.open(p));
    REQUIRE(set.load(keys));
    set.keepFile();
  }
  writeOlderSet(p, keys);
}

// Every level file of the saved searches in `dir` written again as the
// versions up to 1.9 wrote theirs (the search ran in keys of `keyWidth`
// bits); how many there were.
std::size_t asOlderVersion(const std::filesystem::path& dir, unsigned int keyWidth) {
  std::size_t files = 0;
  for (const auto& folder : std::filesystem::directory_iterator(dir)) {
    for (const auto& e : std::filesystem::directory_iterator(folder.path())) {
      if (e.path().extension() != ".keys") {
        continue;
      }
      if (keyWidth == 64) {
        asOlderVersion<std::uint64_t>(e.path());
      } else {
        REQUIRE(keyWidth == 128);
        asOlderVersion<Wide>(e.path());
      }
      files++;
    }
  }
  return files;
}

// The saved search in `folder` as a version from before an end's first
// level went into its visited sets left one (LevelSearch::restoreVisited):
// each end's sets without the arrangement of that level, the files as the
// versions up to 1.9 wrote theirs. The arrangements taken out, the start
// end's first.
template <class Key>
std::array<Key, 2> withoutFirstLevels(const std::filesystem::path& folder) {
  const auto keysOf = [](const std::filesystem::path& p) {
    std::vector<Key> keys;
    levels::KeySet<Key> set;
    const bool read = set.open(p) && set.load(keys);
    set.keepFile();
    REQUIRE(read);
    return keys;
  };
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  std::array<Key, 2> firsts{};
  bool named = false;
  for (std::size_t i = 0; i < 2; i++) {
    std::string level0;
    for (const auto& [level, name] : st.side[i].stored) {
      if (level == 0) {
        level0 = name;
      }
    }
    REQUIRE_FALSE(level0.empty());
    const std::vector<Key> first = keysOf(folder / level0);
    REQUIRE(first.size() == 1);
    firsts.at(i) = first.front();
    std::vector<std::string>& sets = i == 0 ? st.visitedSets : st.goalVisitedSets;
    bool gone = false;
    for (auto it = sets.begin(); it != sets.end();) {
      if (*it == level0) {
        // (a set of its own, as a merge cut short leaves a level)
        it = sets.erase(it);
        named = true;
        gone = true;
        continue;
      }
      std::vector<Key> keys = keysOf(folder / *it);
      if (const auto at = std::find(keys.begin(), keys.end(), first.front()); at != keys.end()) {
        keys.erase(at);
        REQUIRE_FALSE(keys.empty());
        writeOlderSet(folder / *it, keys);
        gone = true;
      }
      ++it;
    }
    REQUIRE(gone);
  }
  if (named) {
    REQUIRE(sliding::detail::writeState(folder, st));
  }
  return firsts;
}

// Whether the visited sets of end `side` of the saved search in `folder`
// hold `key`.
template <class Key>
bool visitedHolds(const std::filesystem::path& folder, std::size_t side, Key key) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  for (const std::string& name : side == 0 ? st.visitedSets : st.goalVisitedSets) {
    std::vector<Key> keys;
    levels::KeySet<Key> set;
    const bool read = set.open(folder / name) && set.load(keys);
    set.keepFile();
    REQUIRE(read);
    if (std::binary_search(keys.begin(), keys.end(), key)) {
      return true;
    }
  }
  return false;
}

// The saved search in `folder` (keys of `keyWidth` bits), saved before the
// first levels went into the visited sets (withoutFirstLevels), is taken up
// by `second` and stopped at once, at its depth limit, and saved again:
// the level each end lacks is put back where it is the older of two the
// end lacks (the end that made the last move, whose level before that
// waits too), as the search is taken up; the others are told as waiting
// for the first move, and are not in yet.
template <class Key>
void checkFirstLevelsBack(const std::filesystem::path& folder, SlideSearch& second,
                          const std::function<std::optional<Separation>(SlideSearch&)>& run) {
  const std::array<Key, 2> firsts = withoutFirstLevels<Key>(folder);
  CHECK_FALSE(visitedHolds<Key>(folder, 0, firsts[0]));
  CHECK_FALSE(visitedHolds<Key>(folder, 1, firsts[1]));
  std::string carried;
  second.onLog = [&carried](LogLevel, const std::string& text) {
    if (text.starts_with("Carried on the saved search in ")) {
      carried = text;
    }
  };
  CHECK_FALSE(run(second).has_value());
  REQUIRE(second.outcome == SlideOutcome::Stopped);
  REQUIRE(second.saved);
  CHECK(second.resumed);
  INFO(carried);
  // both ends have a level that waits for the first move, one of them its
  // first level; the other end's first level went in before
  const std::size_t waits = carried.find(" What waited to go into them goes in beside the first "
                                         "move (the start end's level ");
  REQUIRE(waits != std::string::npos);
  CHECK(carried.find("; the goal end's level ", waits) != std::string::npos);
  const bool startWaits = carried.find("the start end's level 0, 1 arrangements", waits) !=
                          std::string::npos;
  const bool goalWaits = carried.find("the goal end's level 0, 1 arrangements", waits) !=
                         std::string::npos;
  CHECK(startWaits != goalWaits);
  CHECK(visitedHolds<Key>(folder, 0, firsts[0]) == !startWaits);
  CHECK(visitedHolds<Key>(folder, 1, firsts[1]) == !goalWaits);
}

// The endings of the level files of the saved searches in `dir`.
std::map<std::string, std::string> levelEndings(const std::filesystem::path& dir) {
  std::map<std::string, std::string> endings;
  for (const auto& folder : std::filesystem::directory_iterator(dir)) {
    for (const auto& e : std::filesystem::directory_iterator(folder.path())) {
      if (e.path().extension() == ".keys") {
        endings[e.path().filename().string()] = fileEnding(e.path());
      }
    }
  }
  return endings;
}

}  // namespace

// A search saved by a version up to 1.9 (its level files not compressed)
// is carried on by this one: every file of it is written again as this
// version writes its files, under its own name, and the search goes on to
// the path a search with no stops finds. With nested slides (the visited
// sets) and without (the levels kept), from both ends and from one.
TEST_CASE("sliding: a search saved by an earlier version is carried on, its files compressed",
          "[sliding][resume][parallel][slow]") {
  const ScratchDir scratch("slideolder");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledBoard(37);
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  struct Kind {
    const char* name;
    std::function<SlideSearch()> make;
    std::function<std::optional<Separation>(SlideSearch&)> run;
    std::uint64_t stopAt;
  };
  const std::vector<Kind> kinds = {
      {"nested slides, both ends",
       [&] {
         SlideSearch s = nestedSearch(3);
         s.threads = 2;
         s.workDir = dir.string();
         s.memoryLevelBytes = 1;
         return s;
       },
       [&](SlideSearch& s) { return findSlidePath(g.puz, g.pr(), *g.start, s); }, 10},
      {"the levels kept, one end",
       [&] {
         SlideSearch s;
         s.oneEnd = true;
         s.threads = 3;
         s.workDir = dir.string();
         s.memoryLevelBytes = 1;
         return s;
       },
       [&](SlideSearch& s) { return findSlidePath(f.puz, f.pr(), *f.start, s); }, 40},
      {"the levels kept, both ends",
       [&] {
         SlideSearch s;
         s.threads = 3;
         s.workDir = dir.string();
         s.memoryLevelBytes = 1;
         return s;
       },
       [&](SlideSearch& s) { return findSlidePath(f.puz, f.pr(), *f.start, s); }, 40},
  };
  const std::string older(levels::kOlderSetMagic, sizeof(levels::kOlderSetMagic));
  const std::string current(levels::kSetMagic, sizeof(levels::kSetMagic));
  for (const Kind& kind : kinds) {
    INFO(kind.name);
    SlideSearch straight = kind.make();
    const std::optional<Separation> whole = kind.run(straight);
    REQUIRE(whole.has_value());
    REQUIRE(whole->getMoves() > kind.stopAt);
    REQUIRE(std::filesystem::is_empty(dir));
    // stopped part of the way, saved; then its files as an earlier
    // version wrote them
    unsigned int keyWidth = 0;
    unsigned int savedDepth = 0;
    auto savedByOlder = [&] {
      StopSource stop;
      SlideSearch first = kind.make();
      first.stop = stop.token();
      first.onDepth = [&](std::uint64_t at) {
        if (at >= kind.stopAt) {
          stop.request(StopKind::Pause);
        }
      };
      CHECK_FALSE(kind.run(first).has_value());
      REQUIRE(first.outcome == SlideOutcome::Stopped);
      REQUIRE(first.saved);
      keyWidth = first.keyWidth;
      savedDepth = static_cast<unsigned int>(first.depth);
      const std::size_t files = asOlderVersion(dir, first.keyWidth);
      for (const auto& [name, ending] : levelEndings(dir)) {
        REQUIRE(ending == older);
      }
      return files;
    };
    // what the search stopped there and carried on comes to, its files as
    // this version wrote them
    std::uint64_t visited = 0;
    {
      StopSource stop;
      SlideSearch first = kind.make();
      first.stop = stop.token();
      first.onDepth = [&](std::uint64_t at) {
        if (at >= kind.stopAt) {
          stop.request(StopKind::Pause);
        }
      };
      CHECK_FALSE(kind.run(first).has_value());
      REQUIRE(first.saved);
      SlideSearch on = kind.make();
      const std::optional<Separation> path = kind.run(on);
      REQUIRE(path.has_value());
      REQUIRE(on.resumed);
      CHECK(on.convertedFiles == 0);
      visited = on.visited;
      REQUIRE(std::filesystem::is_empty(dir));
    }

    // carried on to the end
    {
      const std::size_t files = savedByOlder();
      REQUIRE(files >= 3);
      SlideSearch on = kind.make();
      std::vector<LogLine> told;
      on.onLog = [&told](LogLevel level, const std::string& text) {
        told.push_back(LogLine{level, text});
      };
      const std::optional<Separation> path = kind.run(on);
      REQUIRE(path.has_value());
      CHECK(on.resumed);
      CHECK(on.convertedFiles == files);
      CHECK(on.unconvertedFiles == 0);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(on.visited == visited);
      CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
        return l.level == LogLevel::Info &&
               l.text.find("was written by an earlier version of the program") !=
                   std::string::npos;
      }));
      CHECK(std::none_of(told.begin(), told.end(), [](const LogLine& l) {
        return l.level == LogLevel::Warning || l.level == LogLevel::Error;
      }));
      CHECK(std::filesystem::is_empty(dir));
    }

    // With nested slides, saved by a version from before an end's first
    // level went into its visited sets: the sets lack those and the level
    // that waited. An end that lacks two gets the older as the search is
    // taken up, before anything is searched; the newest of each end goes
    // in beside the first move (SLIDE-PAUSE-KEEP-WORK-PLAN, group P), and
    // the search goes on to the path and the count of one never stopped.
    if (kind.make().nested) {
      const std::size_t files = savedByOlder();
      std::vector<std::filesystem::path> folders;
      for (const auto& e : std::filesystem::directory_iterator(dir)) {
        folders.push_back(e.path());
      }
      REQUIRE(folders.size() == 1);
      SlideSearch second = kind.make();
      second.maxDepth = savedDepth;
      if (keyWidth == 64) {
        checkFirstLevelsBack<std::uint64_t>(folders.front(), second, kind.run);
      } else {
        REQUIRE(keyWidth == 128);
        checkFirstLevelsBack<Wide>(folders.front(), second, kind.run);
      }
      CHECK(second.convertedFiles == files);
      SlideSearch on = kind.make();
      std::vector<std::string> said;
      std::mutex saidMutex;
      on.onLog = [&](LogLevel, const std::string& text) {
        const std::lock_guard<std::mutex> lock(saidMutex);
        said.push_back(text);
      };
      const std::optional<Separation> path = kind.run(on);
      REQUIRE(path.has_value());
      CHECK(on.resumed);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(on.visited == visited);
      // what waited went in beside the first move, and was told
      CHECK(std::ranges::any_of(said, [&](const std::string& text) {
        return text.starts_with("What waited to go into the visited sets of the saved search "
                                "went in beside move " + std::to_string(savedDepth + 1) + ", in ");
      }));
      CHECK(std::filesystem::is_empty(dir));
    }

    // carried on for one level and saved again: every file in the folder
    // is this version's, under the names the state had
    {
      const std::size_t files = savedByOlder();
      const std::map<std::string, std::string> before = levelEndings(dir);
      StopSource point;
      point.request(StopKind::Pause);
      SlideSearch second = kind.make();
      second.savePoint = point.token();
      CHECK_FALSE(kind.run(second).has_value());
      REQUIRE(second.outcome == SlideOutcome::Stopped);
      REQUIRE(second.saved);
      CHECK(second.resumed);
      CHECK(second.convertedFiles == files);
      const std::map<std::string, std::string> after = levelEndings(dir);
      REQUIRE_FALSE(after.empty());
      for (const auto& [name, ending] : after) {
        INFO(name);
        CHECK(ending == current);
      }
      SlideSearch on = kind.make();
      const std::optional<Separation> path = kind.run(on);
      REQUIRE(path.has_value());
      CHECK(on.resumed);
      CHECK(on.convertedFiles == 0);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(std::filesystem::is_empty(dir));
    }

    // stopped before the files are written again: they stay as they
    // were, the search is saved as it was, and the next carry-on writes
    // them (with nested slides the level that waited to go into the
    // visited sets waits still: it goes in beside a first move, and the
    // stop came before one)
    {
      const std::size_t files = savedByOlder();
      const std::map<std::string, std::string> before = levelEndings(dir);
      StopSource stop;
      stop.request(StopKind::Pause);
      SlideSearch second = kind.make();
      second.stop = stop.token();
      CHECK_FALSE(kind.run(second).has_value());
      REQUIRE(second.outcome == SlideOutcome::Stopped);
      REQUIRE(second.saved);
      CHECK(second.convertedFiles == 0);
      CHECK(second.unconvertedFiles == files);
      std::size_t left = 0;
      for (const auto& [name, ending] : levelEndings(dir)) {
        INFO(name);
        if (before.contains(name)) {
          CHECK(ending == older);
          left++;
        } else {
          CHECK(ending == current);
        }
      }
      REQUIRE(left > 0);
      SlideSearch on = kind.make();
      const std::optional<Separation> path = kind.run(on);
      REQUIRE(path.has_value());
      CHECK(on.resumed);
      CHECK(on.convertedFiles == left);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(std::filesystem::is_empty(dir));
    }

    // no room to write them again (every write fails): they are read as
    // they are, nothing of the saved search is lost, and the next carry-on
    // with room writes them
    {
      const std::size_t files = savedByOlder();
      SlideSearch second = kind.make();
      second.failWriteAt = 1;
      std::vector<LogLine> told;
      second.onLog = [&told](LogLevel level, const std::string& text) {
        told.push_back(LogLine{level, text});
      };
      CHECK_FALSE(kind.run(second).has_value());
      CHECK(second.outcome == SlideOutcome::Disk);
      // carried on and stopped at its first write (with nested slides the
      // merge of the level that waited, beside the first move, or a run of
      // that move); never left unread
      CHECK(second.resumed != second.savedUnread);
      CHECK(second.resumed);
      CHECK(second.convertedFiles == 0);
      if (second.resumed) {
        CHECK(second.unconvertedFiles == files);
      }
      CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
        return l.level == LogLevel::Warning &&
               l.text.find("The search reads them as they are") != std::string::npos;
      }));
      SlideSearch on = kind.make();
      const std::optional<Separation> path = kind.run(on);
      REQUIRE(path.has_value());
      CHECK(on.resumed);
      CHECK(on.convertedFiles > 0);
      CHECK(on.unconvertedFiles == 0);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(std::filesystem::is_empty(dir));
    }
  }
  std::filesystem::remove_all(dir);
}

#endif

// The files of the levels compressed well, fast or not at all: the same
// search, level for level, and a search saved with one is carried on with
// another.
TEST_CASE("sliding: the levels' files compressed or not, the same search",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidecompress");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  SlideSearch straight;
  straight.oneEnd = true;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());
  CHECK(straight.diskBytes == 0);

  std::uint64_t plain = 0;
  for (const int compression : {0, 1, 9}) {
    INFO("compression " << compression);
    SlideSearch s;
    s.oneEnd = true;
    s.threads = 3;
    s.workDir = dir.string();
    s.memoryLevelBytes = 1;
    s.compression = compression;
    const std::optional<Separation> path = findSlidePath(f.puz, f.pr(), *f.start, s);
    REQUIRE(path.has_value());
    CHECK(placesAlong(*path) == placesAlong(*whole));
    CHECK(s.visited == straight.visited);
    CHECK(s.diskBytes > 0);
    if (compression == 0) {
      plain = s.diskBytes;
    } else {
      CHECK(s.diskBytes < plain);
    }
    CHECK(std::filesystem::is_empty(dir));
  }

  // stopped between two levels with its files as they are, carried on
  // with them compressed
  StopSource point;
  point.request(StopKind::Pause);
  SlideSearch first;
  first.oneEnd = true;
  first.workDir = dir.string();
  first.memoryLevelBytes = 1;
  first.compression = 0;
  first.savePoint = point.token();
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
  REQUIRE(first.outcome == SlideOutcome::Stopped);
  REQUIRE(first.saved);
  SlideSearch second;
  second.oneEnd = true;
  second.workDir = dir.string();
  second.memoryLevelBytes = 1;
  const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
  REQUIRE(rest.has_value());
  CHECK(second.resumed);
  CHECK(placesAlong(*rest) == placesAlong(*whole));
  CHECK(second.visited == straight.visited);
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

// A write that fails while a level is made (a disk that fills) does not
// cost the search: the files of the level being made go, there is room
// again, and the search is saved at its last whole level for a search of
// the same start to carry on, wherever in its work the write failed.
TEST_CASE("sliding: a search that cannot write a file is saved at its last whole level",
          "[sliding][resume][parallel][slow]") {
  const ScratchDir scratch("slidewrite");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  SlideSearch straight;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());

  unsigned int failures = 0;
  unsigned int finished = 0;
  for (std::uint64_t at = 3000; finished == 0; at += at / 2) {
    INFO("the write past " << at << " bytes fails");
    REQUIRE(at < (std::uint64_t{1} << 40));
    std::vector<LogLine> told;
    SlideSearch first;
    first.threads = 2;
    first.workDir = dir.string();
    first.memoryLevelBytes = 1;
    first.failWriteAt = at;
    first.failWriteOnce = true;
    first.onLog = [&told](LogLevel level, const std::string& text) {
      if (level != LogLevel::Debug) {
        told.push_back(LogLine{level, text});
      }
    };
    const std::optional<Separation> path = findSlidePath(f.puz, f.pr(), *f.start, first);
    if (path.has_value()) {
      // the search wrote less than that: nothing failed
      CHECK(first.outcome == SlideOutcome::Found);
      CHECK(first.visited == straight.visited);
      finished++;
    } else {
      failures++;
      REQUIRE(first.outcome == SlideOutcome::Disk);
      REQUIRE(first.saved);
      CHECK(first.diskHeldToFree);
      CHECK(first.error.find("Could not write the search's files") != std::string::npos);
      CHECK(first.visited < straight.visited);
      CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
        return l.level == LogLevel::Warning &&
               l.text.find("The search is saved") != std::string::npos;
      }));
      CHECK_FALSE(std::filesystem::is_empty(dir));

      SlideSearch second;
      second.threads = 3;
      second.workDir = dir.string();
      second.memoryLevelBytes = 1;
      const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
      REQUIRE(rest.has_value());
      CHECK(second.resumed);
      CHECK(second.outcome == SlideOutcome::Found);
      CHECK(rest->getMoves() == 81);
      CHECK(placesAlong(*rest) == placesAlong(*whole));
      CHECK(second.visited == straight.visited);
    }
    CHECK(std::filesystem::is_empty(dir));
  }
  // the write failed at many places of the search's work before it got through
  CHECK(failures >= 8);
  std::filesystem::remove_all(dir);
}

// When the disk stays full, so that the search cannot save itself either,
// it is left as it was last saved while it ran: the files that save named
// are all still there. Without such a save there is nothing to keep.
TEST_CASE("sliding: a search that cannot save itself is left as it was last saved",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidefull");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  SlideSearch straight;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());

  // its levels in memory, so that only its saves write, one after every
  // level whatever a save takes (with SaveCadence's wait, 50 times the
  // last save, a machine with a slower disk ended the search before its
  // second save and never filled the disk); the disk fills in the middle
  // of one of them
  {
    std::vector<LogLine> told;
    SlideSearch first;
    first.threads = 2;
    first.workDir = dir.string();
    first.autosaveFloorSeconds = 0;
    first.autosaveEveryLevel = true;
    first.failWriteAt = 60000;
    first.onLog = [&told](LogLevel level, const std::string& text) {
      if (level != LogLevel::Debug) {
        told.push_back(LogLine{level, text});
      }
    };
    CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Disk);
    REQUIRE(first.saved);
    CHECK(first.diskHeldToFree);
    CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
      return l.level == LogLevel::Warning &&
             l.text.find("The search is saved") != std::string::npos &&
             l.text.find("as it was last saved while it ran") != std::string::npos;
    }));
    CHECK_FALSE(std::filesystem::is_empty(dir));

    SlideSearch second;
    second.threads = 3;
    second.workDir = dir.string();
    const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
    REQUIRE(rest.has_value());
    CHECK(second.resumed);
    CHECK(rest->getMoves() == 81);
    CHECK(placesAlong(*rest) == placesAlong(*whole));
    CHECK(second.visited == straight.visited);
    CHECK(std::filesystem::is_empty(dir));
  }

  // the disk full from the first save on: no save to go back to, and the
  // levels in memory cannot be written, so nothing is kept
  {
    SlideSearch first;
    first.threads = 2;
    first.workDir = dir.string();
    first.autosaveFloorSeconds = 0;
    first.failWriteAt = 1;
    CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Disk);
    CHECK_FALSE(first.saved);
    CHECK(first.error.find("Could not write the search's files") != std::string::npos);
    CHECK(std::filesystem::is_empty(dir));
  }
  // and when not even the first file can be written
  {
    SlideSearch first;
    first.workDir = dir.string();
    first.memoryLevelBytes = 1;
    first.failWriteAt = 1;
    CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Disk);
    CHECK_FALSE(first.saved);
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
}

#ifndef _WIN32
// A save whose write fails only once its file is open (the disk full when
// the bytes still buffered go out at the close) is a failed save (cleanup
// item 4.1): the last good state.bin stays as it was, never replaced by a
// file cut short, and the search is left as that save has it, to be
// carried on to the same path. Before, the error at the close was lost:
// the cut file took state.bin's place, the run said it was saved, and the
// next Continue could not read it.
TEST_CASE("sliding: a state.bin whose write fails leaves the last good one",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidestatefull");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  SlideSearch straight;
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, straight);
  REQUIRE(whole.has_value());

  auto stateFile = [&dir] {
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
      if (e.path().filename() == "state.bin") {
        return e.path();
      }
    }
    return std::filesystem::path();
  };
  auto bytesOf = [](const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  };

  // Every set in a file, so that a save writes its state.bin alone, and a
  // save after every level. After a few levels the disk fills (files may
  // hold 16 bytes, fewer than any state.bin) and a save point is asked
  // for: the save of the stop is the write that fails.
  constexpr unsigned int kFullAt = 12;
  std::optional<test::FileSizeLimit> full;
  std::string lastGood;
  StopSource point;
  unsigned int levels = 0;
  std::vector<LogLine> told;
  SlideSearch first;
  first.threads = 2;
  first.workDir = dir.string();
  first.memoryLevelBytes = 1;
  first.autosaveFloorSeconds = 0;
  first.autosaveEveryLevel = true;
  first.savePoint = point.token();
  first.onLevel = [&](const std::string&) {
    if (++levels == kFullAt) {
      lastGood = bytesOf(stateFile());
      full.emplace(16);
      point.request(StopKind::Pause);
    }
  };
  first.onLog = [&told](LogLevel level, const std::string& text) {
    told.push_back(LogLine{level, text});
  };
  CHECK_FALSE(findSlidePath(f.puz, f.pr(), *f.start, first).has_value());
  full.reset();
  REQUIRE(levels == kFullAt);
  REQUIRE(first.outcome == SlideOutcome::Stopped);
  REQUIRE(lastGood.size() > 16);
  // the save failed, and the search is left as the one before it saved it
  CHECK(first.saved);
  CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
    return l.text.find("The search's state could not be written") != std::string::npos;
  }));
  CHECK(std::any_of(told.begin(), told.end(), [](const LogLine& l) {
    return l.text.find("as it was last saved while it ran") != std::string::npos;
  }));
  const std::filesystem::path state = stateFile();
  REQUIRE_FALSE(state.empty());
  CHECK(bytesOf(state) == lastGood);
  // and the failed save's temporary file is gone
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    CHECK(e.path().extension() != ".tmp");
  }

  // carried on from that save to the same path
  SlideSearch second;
  second.threads = 3;
  second.workDir = dir.string();
  const std::optional<Separation> rest = findSlidePath(f.puz, f.pr(), *f.start, second);
  REQUIRE(rest.has_value());
  CHECK(second.resumed);
  CHECK(rest->getMoves() == 81);
  CHECK(placesAlong(*rest) == placesAlong(*whole));
  CHECK(second.visited == straight.visited);
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

#endif

// What making a level took on the disk at its most is measured, for what
// the next will take; and the levels kept for tracing the path back are
// thinned once they take half the disk the search may use, the files of
// those thinned out gone at once though the last save named them.
TEST_CASE("sliding: the levels kept are thinned at half the disk budget",
          "[sliding][parallel]") {
  const ScratchDir scratch("slidethin");
  const std::filesystem::path dir = scratch.path() / "work";
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  auto search = [&] {
    SlideSearch s;
    s.oneEnd = true;
    s.threads = 2;
    s.workDir = dir.string();
    s.memoryLevelBytes = 1;
    s.autosaveFloorSeconds = 0;
    return s;
  };
  SlideSearch all = search();
  all.measureLevelBytes = 1;
  std::string levelLine;
  all.onLog = [&levelLine](LogLevel level, const std::string& text) {
    if (level == LogLevel::Debug && text.find("making it took") != std::string::npos) {
      levelLine = text;
    }
  };
  const std::optional<Separation> whole = findSlidePath(f.puz, f.pr(), *f.start, all);
  REQUIRE(whole.has_value());
  CHECK(all.levelInterval == 1);
  // a level's runs and merges take more than the level
  CHECK(all.levelWorkRatio > 1);
  CHECK(levelLine.find("times a level's bytes") != std::string::npos);
  // too small to measure unless told: the search goes by the fixed share
  SlideSearch unmeasured = search();
  REQUIRE(findSlidePath(f.puz, f.pr(), *f.start, unmeasured).has_value());
  CHECK(unmeasured.levelWorkRatio == 0);

  SlideSearch tight = search();
  tight.diskBudget = all.diskBytes;
  const std::optional<Separation> path = findSlidePath(f.puz, f.pr(), *f.start, tight);
  REQUIRE(path.has_value());
  CHECK(tight.outcome == SlideOutcome::Found);
  CHECK(tight.levelInterval >= 2);
  // as short a path; the levels searched again across the gaps count too
  CHECK(path->getMoves() == whole->getMoves());
  CHECK(tight.visited >= all.visited);
  CHECK(tight.diskBytes < all.diskBytes);
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

namespace {

// The lines a search writes for the log, from whichever thread.
struct SlideLog {
  std::mutex m;
  std::vector<std::string> lines;
  void watch(SlideSearch& s) {
    s.onLog = [this](LogLevel, const std::string& line) {
      const std::lock_guard<std::mutex> lock(m);
      lines.push_back(line);
    };
  }
  [[nodiscard]] bool says(const std::string& text) {
    const std::lock_guard<std::mutex> lock(m);
    return std::any_of(lines.begin(), lines.end(), [&](const std::string& line) {
      return line.find(text) != std::string::npos;
    });
  }
};

// Every file under a folder with its bytes: a saved search as it stands.
std::map<std::string, std::string> folderFiles(const std::filesystem::path& dir) {
  std::map<std::string, std::string> files;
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

}  // namespace

// Cleanup item 18.4. With nested slides the level that leaves the two
// newest is merged into the visited sets by one thread while the others
// expand the next: deep in a search that merge takes minutes, and it heard
// no stop, so Pause and Abort (and every call of the window behind them)
// waited for it. It looks at the token now. The set being made is let go,
// the sets it was made of stay, and a level that never went in is put back
// when the search is carried on. The tests stop it at a chosen arrangement
// of a chosen merge (SlideSearch::onVisitedMerge), early and late in the
// search, in the first of a level's two merges and in the second: stopped,
// saved and carried on, the search finds the path of a search never
// stopped, through the same arrangements.
TEST_CASE("sliding: a stop ends a merge into the visited sets and the search is carried on",
          "[sliding][resume][parallel]") {
  const ScratchDir scratch("slidevisitedstop");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledBoard(37);
  auto gridSearch = [] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    return s;
  };

  // a search never stopped: its path, and the arrangements its merges take
  bool fromGoal = false;
  SlideSearch straight = gridSearch();
  std::uint64_t taken = 0;
  std::uint64_t merges = 0;
  straight.onVisitedMerge = [&](std::uint64_t at) {
    taken++;
    merges += at == 1 ? 1 : 0;
  };
  const std::optional<Separation> whole = searched(g, straight, fromGoal);
  REQUIRE(whole.has_value());
  REQUIRE(fromGoal);
  REQUIRE(merges >= 8);
  REQUIRE(taken >= 200);

  for (const std::uint64_t at :
       {std::uint64_t{1}, std::uint64_t{2}, taken / 50, taken / 9, taken / 4, taken / 2,
        taken - taken / 5, taken - 1, taken}) {
    INFO("stopped at arrangement " << at << " of " << taken << " merged");
    const StopSource stop;
    SlideSearch first = gridSearch();
    first.workDir = dir.string();
    first.stop = stop.token();
    std::uint64_t seen = 0;
    first.onVisitedMerge = [&](std::uint64_t) {
      if (++seen == at) {
        stop.request(StopKind::Pause);
      }
    };
    SlideLog log;
    log.watch(first);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.saved);
    // the merge ended at that arrangement: it took no other
    CHECK(seen == at);
    CHECK(log.says("A merge into the visited sets was stopped"));

    SlideSearch second = gridSearch();
    second.threads = 3;
    second.workDir = dir.string();
    const std::optional<Separation> rest = searched(g, second, fromGoal);
    REQUIRE(rest.has_value());
    CHECK(second.resumed);
    CHECK(rest->getMoves() == whole->getMoves());
    CHECK(placesAlong(*rest) == placesAlong(*whole));
    checkGridPath(g, *rest);
    CHECK(second.visited == straight.visited);
    // the folder goes with the search
    CHECK(std::filesystem::is_empty(dir));
  }

  // an abort ends the merge as well, and nothing is saved
  {
    const StopSource stop;
    SlideSearch gone = gridSearch();
    gone.workDir = dir.string();
    gone.stop = stop.token();
    std::uint64_t seen = 0;
    gone.onVisitedMerge = [&](std::uint64_t) {
      if (++seen == taken / 3) {
        stop.request(StopKind::Abort);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, gone).has_value());
    CHECK(gone.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(gone.saved);
    CHECK(seen == taken / 3);
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
}

// A search saved between two levels has a level still waiting to go into
// the visited sets. Taken up again, that level goes in beside the first
// move, as it would have in the run that stopped (restoreVisited hands it
// back; SLIDE-PAUSE-KEEP-WORK-PLAN, group P): nothing is merged while the
// saved search is taken up, and a stop in that merge cuts the first move as
// a stop cuts any move, the search saved again where it stood.
//
// Only a search whose visited sets lack more than one level of an end
// merges as it is taken up (one saved by a version from before the start
// went in; here, a state that names no visited sets): the older levels, one
// after another, before anything is searched. A stop there leaves the saved
// search exactly as it was, every file of it, to be taken up by the next
// run; an abort throws it away. So does a stop in the merge of
// SlideSearch::takeUpSerially, the way every version up to 2.3 took.
TEST_CASE("sliding: a stop while a saved search is taken up leaves it as it was saved",
          "[sliding][resume][keepwork][parallel]") {
  const ScratchDir scratch("slidetakeupstop");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledBoard(37);
  auto gridSearch = [] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    return s;
  };
  bool fromGoal = false;
  SlideSearch straight = gridSearch();
  const std::optional<Separation> whole = searched(g, straight, fromGoal);
  REQUIRE(whole.has_value());
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= 12);
  const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, gridSearch()).folder;

  // stopped `depth` moves deep, between two levels, and saved
  auto savedAt = [&](std::uint64_t depth) {
    const StopSource stop;
    SlideSearch first = gridSearch();
    first.workDir = dir.string();
    first.stop = stop.token();
    first.onDepth = [&](std::uint64_t at) {
      if (at >= depth) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    REQUIRE(first.saved);
  };
  // the next run takes it up, to the path of a search never stopped
  auto carriedOn = [&] {
    SlideSearch third = gridSearch();
    third.threads = 3;
    third.workDir = dir.string();
    const std::optional<Separation> rest = searched(g, third, fromGoal);
    REQUIRE(rest.has_value());
    CHECK(third.resumed);
    CHECK(rest->getMoves() == moves);
    CHECK(placesAlong(*rest) == placesAlong(*whole));
    checkGridPath(g, *rest);
    CHECK(third.visited == straight.visited);
    CHECK(std::filesystem::is_empty(dir));
  };

  // The level that waited: stopped at the first arrangement a merge takes,
  // which is never the taking up's.
  int inFirstMove = 0;
  for (const std::uint64_t depth : {4U, 6U, 9U, moves - 2U}) {
    INFO("saved " << depth << " moves deep");
    savedAt(depth);
    const std::map<std::string, std::string> saved = folderFiles(dir);
    REQUIRE(saved.size() >= 3);

    const StopSource stop;
    SlideSearch second = gridSearch();
    second.workDir = dir.string();
    second.stop = stop.token();
    std::uint64_t seen = 0;
    unsigned int told = 0;
    unsigned int toldAtStop = 0;
    second.onVisitedMerge = [&](std::uint64_t) {
      if (++seen == 1) {
        toldAtStop = told;
      }
      stop.request(StopKind::Pause);
    };
    second.onDepth = [&](std::uint64_t) { told++; };
    SlideLog log;
    log.watch(second);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    CHECK(seen == 1);
    // the search was carried on and making its levels: a move cut short
    CHECK(second.resumed);
    CHECK(toldAtStop >= 1);
    CHECK(second.levelCut);
    CHECK_FALSE(log.says("was taken up: it is kept as it was saved"));
    CHECK(log.says("A merge into the visited sets was stopped"));
    if (toldAtStop == 1) {
      // in its first move: the merge of the level that waited, which the
      // taking up said was to come and which never came whole
      inFirstMove++;
      CHECK(second.depth == depth);
      CHECK(log.says(" What waited to go into them goes in beside the first move (the "));
      CHECK_FALSE(log.says("What waited to go into the visited sets of the saved search went in"));
      // the saved search's files are all as they were, but for its state,
      // written again: the level is in the list, a set of its own
      const std::map<std::string, std::string> now = folderFiles(dir);
      CHECK(now.size() == saved.size());
      for (const auto& [name, bytes] : saved) {
        INFO(name);
        REQUIRE(now.contains(name));
        if (!name.ends_with("state.bin")) {
          CHECK(now.at(name) == bytes);
        }
      }
    }
    carriedOn();
  }
  // most of them had a level waiting that the first move merged (where it
  // went in without a merge, the stop came in a later move's)
  CHECK(inFirstMove >= 2);

  // The saved search as one whose state names no visited sets: every level
  // older than an end's newest two is to go into them again.
  auto withoutSets = [&] {
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(folder, st, true));
    std::set<std::string> levels;
    for (const sliding::detail::SavedSide& side : st.side) {
      levels.insert(side.prev);
      levels.insert(side.cur);
      for (const auto& [level, name] : side.stored) {
        levels.insert(name);
      }
    }
    for (const std::vector<std::string>* sets : {&st.visitedSets, &st.goalVisitedSets}) {
      for (const std::string& name : *sets) {
        if (!levels.contains(name)) {
          std::filesystem::remove(folder / name);
        }
      }
    }
    st.visitedSets.clear();
    st.goalVisitedSets.clear();
    REQUIRE(sliding::detail::writeState(folder, st));
  };

  // Its older levels go in as it is taken up: stopped at the first
  // arrangement a merge takes there, it is left as it was.
  int inTakeUp = 0;
  for (const std::uint64_t depth : {8U, 10U, moves - 2U}) {
    INFO("saved " << depth << " moves deep, its state naming no visited sets");
    savedAt(depth);
    withoutSets();
    const std::map<std::string, std::string> saved = folderFiles(dir);

    const StopSource stop;
    SlideSearch second = gridSearch();
    second.workDir = dir.string();
    second.stop = stop.token();
    std::uint64_t seen = 0;
    bool searching = false;
    second.onVisitedMerge = [&](std::uint64_t) {
      seen++;
      stop.request(StopKind::Pause);
    };
    second.onDepth = [&](std::uint64_t) { searching = true; };
    SlideLog log;
    log.watch(second);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    CHECK(seen == 1);
    if (!searching) {
      // the merge was the taking up's: nothing was searched, nothing written
      inTakeUp++;
      CHECK_FALSE(second.resumed);
      CHECK_FALSE(second.levelCut);
      CHECK(log.says("was taken up: it is kept as it was saved"));
      CHECK(folderFiles(dir) == saved);
    }
    carriedOn();
  }
  CHECK(inTakeUp >= 2);

  // The way every version up to 2.3 took (SlideSearch::takeUpSerially): the
  // level that waited merged as the search is taken up, and a stop there
  // leaves it as it was saved.
  int serially = 0;
  for (const std::uint64_t depth : {4U, 6U, 9U, moves - 2U}) {
    INFO("saved " << depth << " moves deep, taken up with the level merged first");
    savedAt(depth);
    const std::map<std::string, std::string> saved = folderFiles(dir);
    const StopSource stop;
    SlideSearch second = gridSearch();
    second.takeUpSerially = true;
    second.workDir = dir.string();
    second.stop = stop.token();
    bool searching = false;
    second.onVisitedMerge = [&](std::uint64_t) { stop.request(StopKind::Pause); };
    second.onDepth = [&](std::uint64_t) { searching = true; };
    SlideLog log;
    log.watch(second);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, second).has_value());
    REQUIRE(second.outcome == SlideOutcome::Stopped);
    CHECK(second.saved);
    if (!searching) {
      serially++;
      CHECK_FALSE(second.resumed);
      CHECK(log.says("was taken up: it is kept as it was saved"));
      CHECK_FALSE(log.says("goes in beside the first move"));
      CHECK(folderFiles(dir) == saved);
    }
    carriedOn();
  }
  CHECK(serially >= 2);

  // an abort while the older levels go in: the saved search goes, as when a
  // running search is aborted
  savedAt(10);
  withoutSets();
  const StopSource stop;
  SlideSearch gone = gridSearch();
  gone.workDir = dir.string();
  gone.stop = stop.token();
  bool searching = false;
  gone.onVisitedMerge = [&](std::uint64_t) { stop.request(StopKind::Abort); };
  gone.onDepth = [&](std::uint64_t) { searching = true; };
  SlideLog log;
  log.watch(gone);
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, gone).has_value());
  CHECK(gone.outcome == SlideOutcome::Stopped);
  CHECK_FALSE(gone.saved);
  CHECK_FALSE(searching);
  CHECK(log.says("aborted while its saved search was taken up"));
  CHECK(std::filesystem::is_empty(dir));

  // and an abort in the merge beside the first move, as in any move's
  savedAt(9);
  const StopSource stopMove;
  SlideSearch cut = gridSearch();
  cut.workDir = dir.string();
  cut.stop = stopMove.token();
  bool moving = false;
  cut.onVisitedMerge = [&](std::uint64_t) { stopMove.request(StopKind::Abort); };
  cut.onDepth = [&](std::uint64_t) { moving = true; };
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, cut).has_value());
  CHECK(cut.outcome == SlideOutcome::Stopped);
  CHECK_FALSE(cut.saved);
  CHECK(moving);
  CHECK(std::filesystem::is_empty(dir));
  std::filesystem::remove_all(dir);
}

namespace {

// A cell board (cellBoard) whose every piece ends where a path from its
// start leaves it, with a path of at least `least` moves from both ends:
// the first such board of the seeds, so always the same one.
GridBoard deepCellBoard(unsigned int least) {
  for (std::uint64_t seed = 1; seed < 400; seed++) {
    const GridBoard some = cellBoard(seed, false);
    SlideSearch one = nestedSearch(3);
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(some.puz, some.pr(), *some.start, one);
    if (!path || path->getMoves() < 2) {
      continue;
    }
    GridBoard g = endAsGoal(some, *path);
    SlideSearch both = nestedSearch(3);
    LevelSizes levels;
    levels.watch(both);
    const std::optional<Separation> shortest = findSlidePath(g.puz, g.pr(), *g.start, both);
    if (shortest && shortest->getMoves() >= least && levels.fromGoal()) {
      return g;
    }
  }
  FAIL("no cell board has a path of " << least << " moves");
  return cellBoard(1, true);
}

}  // namespace

namespace {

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
std::string keyBytesOf(const std::filesystem::path& file, unsigned int keyWidth) {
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

SavedSets savedSets(const std::filesystem::path& folder, unsigned int keyWidth) {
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
std::array<std::set<unsigned int>, 2> levelsInSets(const SavedSets& s, unsigned int keyWidth) {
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

// A board and a search of it that keeps every level, with nested slides
// (so with visited sets), for the cases of a saved search taken up: `make`
// gives the search in a work folder (and an offload folder beside it, for
// the search that has one).
struct TakeUpKind {
  std::string name;
  const GridBoard* board;
  std::function<SlideSearch(const std::filesystem::path& work)> make;
};

// How a search stopped between two moves gets one move further.
enum class OneMore : std::uint8_t {
  // Taken up, the level that waited going into the visited sets beside
  // that move.
  Beside,
  // Taken up as every version up to 2.3 took one up: the level merged
  // first (SlideSearch::takeUpSerially).
  Serially,
};

// What the merges into the visited sets took of a run, by when: before the
// search told its depth (as a saved search is taken up), in its first move,
// and after.
struct MergeCount {
  std::uint64_t takingUp = 0;
  std::uint64_t firstMove = 0;
  std::uint64_t later = 0;
  unsigned int told = 0;
  void watch(SlideSearch& s) {
    s.onDepth = [this](std::uint64_t) { told++; };
    s.onVisitedMerge = [this](std::uint64_t) {
      (told == 0 ? takingUp : told == 1 ? firstMove : later)++;
    };
  }
};

// The search of `kind` stopped at each depth from `from` to `to` moves, one
// move a run: stopped `from` deep by a depth limit, then taken up, a move
// made, and stopped again, each time `how`. What it was saved as after each
// run, by depth; the last run goes on to the end and gives the path.
struct Stepped {
  std::map<unsigned int, SavedSets> saved;
  std::optional<Separation> path;
  std::uint64_t visited = 0;
  std::uint64_t oneWayRepeats = 0;
  unsigned int keyWidth = 0;
  // the arrangements the merges took as searches were taken up, and in
  // their first moves; the runs that had a level waiting
  std::uint64_t takingUp = 0;
  std::uint64_t firstMoves = 0;
  unsigned int waited = 0;
};

Stepped stepped(const TakeUpKind& kind, unsigned int from, unsigned int to, OneMore how) {
  const ScratchDir scratch("slidetakeupsets");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard& g = *kind.board;
  Stepped out;
  std::filesystem::path folder;
  for (unsigned int depth = from; depth <= to + 1; depth++) {
    INFO(kind.name << ", " << (how == OneMore::Beside ? "beside" : "serially") << ", to "
                   << depth << " moves");
    SlideSearch s = kind.make(dir);
    s.takeUpSerially = how == OneMore::Serially;
    // (the last run to the end)
    s.maxDepth = depth <= to ? depth : 0;
    MergeCount merges;
    merges.watch(s);
    SlideLog log;
    log.watch(s);
    std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
    CHECK(s.resumed == (depth != from));
    const bool waits = log.says(" What waited to go into them goes in beside the first move (the ");
    if (how == OneMore::Beside) {
      // nothing is merged as the search is taken up, and what waited is
      // told as it is taken up and again once it is in
      CHECK(merges.takingUp == 0);
      CHECK(waits ==
            log.says("What waited to go into the visited sets of the saved search went in "
                     "beside move " + std::to_string(depth) + ", in "));
      out.waited += waits ? 1 : 0;
    } else {
      // the level merged before the first move, which has none beside it
      CHECK(merges.firstMove == 0);
      CHECK_FALSE(waits);
    }
    if (depth != from) {
      out.takingUp += merges.takingUp;
      out.firstMoves += merges.firstMove;
    }
    if (depth > to) {
      REQUIRE(path.has_value());
      out.path = std::move(path);
      out.visited = s.visited;
      out.oneWayRepeats = s.oneWayRepeats;
      out.keyWidth = s.keyWidth;
      CHECK(std::filesystem::is_empty(dir));
      break;
    }
    REQUIRE_FALSE(path.has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(s.saved);
    REQUIRE(s.depth == depth);
    if (folder.empty()) {
      folder = dir / searchName(g.puz, g.pr(), *g.start, s).folder;
    }
    out.saved.emplace(depth, savedSets(folder, s.keyWidth));
  }
  return out;
}

// The same search stopped `depth` moves deep in one run from its start.
SavedSets stoppedAt(const TakeUpKind& kind, unsigned int depth) {
  const ScratchDir scratch("slidetakeupone");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard& g = *kind.board;
  SlideSearch s = kind.make(dir);
  s.maxDepth = depth;
  REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  REQUIRE(s.saved);
  REQUIRE(s.depth == depth);
  return savedSets(dir / searchName(g.puz, g.pr(), *g.start, s).folder, s.keyWidth);
}

// A saved search taken up puts the level that waited into its visited sets
// beside its first move: after that move the sets are, set for set, those
// of the search that merged it first (as every version up to 2.3 did) and
// those of a search never stopped, at every depth from `from` on, one move a
// run (each `every`th depth against the search never stopped); and the
// search goes on to the path, the count and the one-way repeats of a search
// never stopped.
void checkTakenUpBeside(const TakeUpKind& kind, unsigned int from, unsigned int every) {
  INFO(kind.name);
  const GridBoard& g = *kind.board;
  const ScratchDir scratch("slidetakeupwhole");
  SlideSearch straight = kind.make(scratch.path() / "work");
  bool fromGoal = false;
  const std::optional<Separation> whole = searched(g, straight, fromGoal);
  REQUIRE(whole.has_value());
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= from + 4);
  const unsigned int to = moves - 2;

  const Stepped beside = stepped(kind, from, to, OneMore::Beside);
  const Stepped serially = stepped(kind, from, to, OneMore::Serially);
  REQUIRE(beside.saved.size() == to - from + 1);
  REQUIRE(serially.saved.size() == beside.saved.size());
  // the same merges, at another time
  CHECK(beside.takingUp == 0);
  CHECK(serially.firstMoves == 0);
  CHECK(beside.firstMoves == serially.takingUp);
  CHECK(beside.firstMoves > 0);
  CHECK(beside.waited >= (to - from) / 2);
  unsigned int inSets = 0;
  for (unsigned int depth = from; depth <= to; depth++) {
    INFO("stopped " << depth << " moves deep");
    const SavedSets& now = beside.saved.at(depth);
    const SavedSets& was = serially.saved.at(depth);
    CHECK(now.depth == was.depth);
    CHECK(now.visited == was.visited);
    CHECK(now.oneWayRepeats == was.oneWayRepeats);
    CHECK(now.levels == was.levels);
    for (std::size_t end = 0; end < 2; end++) {
      INFO((end == 0 ? "the start end's visited sets" : "the goal end's visited sets"));
      REQUIRE(now.sets.at(end).size() == was.sets.at(end).size());
      for (std::size_t k = 0; k < now.sets.at(end).size(); k++) {
        INFO("set " << k);
        CHECK((now.sets.at(end)[k] == was.sets.at(end)[k]));
      }
    }
    // every level older than an end's newest two is in, but the one that
    // waits (the level the last move pushed out of the newest two)
    const std::array<std::set<unsigned int>, 2> in = levelsInSets(now, beside.keyWidth);
    for (std::size_t end = 0; end < 2; end++) {
      for (const auto& [level, keys] : now.levels.at(end)) {
        if (level + 3 <= now.depth.at(end)) {
          INFO((end == 0 ? "start" : "goal") << " level " << level);
          CHECK(in.at(end).contains(level));
        }
      }
      inSets += static_cast<unsigned int>(in.at(end).size());
    }
    if ((depth - from) % every == 0 || depth == to) {
      INFO("against the search stopped there in one run");
      CHECK((now == stoppedAt(kind, depth)));
    }
  }
  CHECK(inSets > 0);
  REQUIRE(beside.path.has_value());
  REQUIRE(serially.path.has_value());
  CHECK(beside.path->getMoves() == moves);
  CHECK(placesAlong(*beside.path) == placesAlong(*whole));
  CHECK(placesAlong(*serially.path) == placesAlong(*whole));
  checkGridPath(g, *beside.path);
  if (fromGoal) {
    // (a search from the start alone ends in the level a thread meets the
    // goal in, counted as far as its threads got: no two runs' counts of
    // that last level need agree, whichever way the search was taken up;
    // its levels and sets up to there are compared above)
    CHECK(beside.oneWayRepeats == straight.oneWayRepeats);
    CHECK(beside.visited == serially.visited);
    CHECK(beside.visited == straight.visited);
  }
}

// A grid board searched from both ends with nested slides, in a key of
// `bits` bits or wider, its copies kept as `packing` says.
TakeUpKind keyedKind(const GridBoard& g, unsigned int bits, SlidePacking packing) {
  return {"the grid board in keys of " + std::to_string(bits) + " bits or wider", &g,
          [bits, packing](const std::filesystem::path& work) {
            SlideSearch s = nestedSearch(3);
            s.threads = 2;
            s.minKeyBits = bits;
            s.packing = packing;
            s.workDir = work.string();
            return s;
          }};
}

}  // namespace

// The level that waited to go into the visited sets as a search was saved
// goes in beside the first move of the run that takes it up
// (SLIDE-PAUSE-KEEP-WORK-PLAN, group P): the sets it leaves are those of the
// merge made first, set for set. From both ends with nested slides, in the
// narrowest key.
TEST_CASE("sliding: a search taken up merges the level that waited beside its first move, to the "
          "same visited sets",
          "[sliding][resume][keepwork][parallel]") {
  const GridBoard g = settledBoard(37);
  checkTakenUpBeside(keyedKind(g, 0, SlidePacking::Auto), 2, 6);
}

// The same in keys of every width, against the search never stopped at
// every depth.
TEST_CASE("sliding: a search taken up merges the level that waited beside its first move, in keys "
          "of every width",
          "[sliding][resume][keepwork][parallel][slow]") {
  const GridBoard g = settledBoard(37);
  const std::array<std::pair<unsigned int, SlidePacking>, 5> keys = {{
      {0, SlidePacking::Auto},
      {128, SlidePacking::Always},
      {192, SlidePacking::Never},
      {256, SlidePacking::Auto},
      {512, SlidePacking::Never},
  }};
  for (const std::pair<unsigned int, SlidePacking>& key : keys) {
    checkTakenUpBeside(keyedKind(g, key.first, key.second), 2, 1);
  }
}

// The same on boards whose one-way moves come back to arrangements searched
// before (which only the visited sets find again): with every level a file
// and the search saving itself as it runs, with levels made in parts, with
// its old levels in an offload folder, from the start alone, and in ranked
// keys.
TEST_CASE("sliding: a search taken up merges the level that waited beside its first move, with "
          "parts, an offload folder and ranked keys",
          "[sliding][resume][keepwork][parts][offload][cells][parallel][slow]") {
  const GridBoard heart = settledHeartBoard(284);
  const auto heartSearch = [](const std::filesystem::path& work) {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    s.workDir = work.string();
    return s;
  };
  const std::vector<TakeUpKind> kinds = {
      {"the heart board", &heart, heartSearch},
      {"the heart board, every level a file, saved as it runs", &heart,
       [&](const std::filesystem::path& work) {
         SlideSearch s = heartSearch(work);
         s.memoryLevelBytes = 1;
         s.autosaveFloorSeconds = 0;
         s.autosaveEveryLevel = true;
         return s;
       }},
      {"the heart board, its levels made in three parts", &heart,
       [&](const std::filesystem::path& work) {
         SlideSearch s = heartSearch(work);
         s.parts = 3;
         return s;
       }},
      {"the heart board, its old levels in an offload folder", &heart,
       [&](const std::filesystem::path& work) {
         SlideSearch s = heartSearch(work);
         s.memoryLevelBytes = 1;
         s.autosaveFloorSeconds = 0;
         s.autosaveEveryLevel = true;
         const std::filesystem::path off = work.parent_path() / "off";
         std::filesystem::create_directories(off);
         s.offload.dir = off.string();
         s.offload.sameDiskOk = true;
         s.offload.pace = OffloadPace::EachLevel;
         return s;
       }},
      {"the heart board from the start alone", &heart,
       [&](const std::filesystem::path& work) {
         SlideSearch s = heartSearch(work);
         s.oneEnd = true;
         return s;
       }},
  };
  for (const TakeUpKind& kind : kinds) {
    checkTakenUpBeside(kind, 2, 4);
  }
  const GridBoard cells = deepCellBoard(10);
  const TakeUpKind ranked{"a cell board in ranked keys", &cells,
                          [](const std::filesystem::path& work) {
                            SlideSearch s = nestedSearch(3);
                            s.ranked = true;
                            s.threads = 2;
                            s.workDir = work.string();
                            return s;
                          }};
  checkTakenUpBeside(ranked, 2, 3);
}

// Ranked keys (SlideSettings::ranked) name a search of their own: stopped
// and carried on, it goes on where it stopped; a search without them never
// takes it up, nor the reverse (decision 0043: the name follows the
// options).
TEST_CASE("sliding: a search with ranked keys is saved and carried on by itself alone",
          "[sliding][cells][resume][parallel]") {
  const ScratchDir scratch("slideranked");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = deepCellBoard(10);
  for (const unsigned int window : {0U, 3U}) {
    INFO("window " << window);
    const auto search = [&](bool ranked) {
      SlideSearch s = nestedSearch(3);
      s.window = window;
      s.ranked = ranked;
      s.threads = 2;
      s.workDir = dir.string();
      return s;
    };
    SlideSearch straight = search(true);
    straight.workDir.clear();
    LevelSizes all;
    all.watch(straight);
    const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
    REQUIRE(whole.has_value());
    REQUIRE(straight.rankedKeys);
    const unsigned int moves = whole->getMoves();
    const SlideSearchName rankedName = searchName(g.puz, g.pr(), *g.start, search(true));
    const SlideSearchName plainName = searchName(g.puz, g.pr(), *g.start, search(false));
    CHECK(rankedName.rankedKeys);
    CHECK(rankedName.keyWidth == 64);
    CHECK_FALSE(plainName.rankedKeys);
    REQUIRE(rankedName.folder != plainName.folder);
    const std::filesystem::path rankedFolder = dir / rankedName.folder;
    const std::filesystem::path plainFolder = dir / plainName.folder;

    for (const unsigned int depth : {1U, 3U, moves - 1U}) {
      INFO("stopped " << depth << " moves deep");
      LevelSizes levels;
      SlideSearch first = search(true);
      first.maxDepth = depth;
      levels.watch(first);
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.outcome == SlideOutcome::Stopped);
      REQUIRE(first.saved);
      CHECK(first.rankedKeys);
      CHECK(stateMagic(rankedFolder) == (window == 0 ? "BTSLSV02" : "BTSLSV03"));
      const std::map<std::string, FileSnapshot> was = snapshot(rankedFolder);
      // a search without ranked keys begins afresh beside it
      SlideSearch other = search(false);
      const std::optional<Separation> otherPath = findSlidePath(g.puz, g.pr(), *g.start, other);
      REQUIRE(otherPath.has_value());
      CHECK_FALSE(other.resumed);
      CHECK(otherPath->getMoves() == moves);
      CHECK(snapshot(rankedFolder) == was);
      // and the same search carries it on, to the path of one run
      SlideSearch rest = search(true);
      levels.watch(rest);
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
      REQUIRE(path.has_value());
      CHECK(rest.resumed);
      CHECK(rest.rankedKeys);
      CHECK(path->getMoves() == moves);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(rest.visited == straight.visited);
      CHECK(levels.lines == all.lines);
      CHECK(std::filesystem::is_empty(dir));
    }

    // the reverse: a search without ranked keys stopped, one with them
    // begins afresh, and the search without carries it on
    SlideSearch first = search(false);
    first.maxDepth = 3;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    CHECK_FALSE(first.rankedKeys);
    const std::map<std::string, FileSnapshot> was = snapshot(plainFolder);
    SlideSearch ranked = search(true);
    const std::optional<Separation> rankedPath = findSlidePath(g.puz, g.pr(), *g.start, ranked);
    REQUIRE(rankedPath.has_value());
    CHECK_FALSE(ranked.resumed);
    CHECK(rankedPath->getMoves() == moves);
    CHECK(snapshot(plainFolder) == was);
    SlideSearch plain = search(false);
    const std::optional<Separation> plainPath = findSlidePath(g.puz, g.pr(), *g.start, plain);
    REQUIRE(plainPath.has_value());
    CHECK(plain.resumed);
    CHECK(plainPath->getMoves() == moves);
    CHECK(std::filesystem::is_empty(dir));
  }
}

// Stage 4's search with a window of levels made from a saved search that
// keeps every level, with ranked keys: from a saved search without them its
// levels are written again in ranked keys (files of its own, no links),
// from one with them they are linked; either way the saved search is left
// as it was, and the window search goes on to the path as one begun with
// the window does.
TEST_CASE("sliding: a saved search without ranked keys is carried on with a window of ranked keys",
          "[sliding][cells][window][resume][parallel]") {
  const ScratchDir scratch("slideranked_window");
  const std::filesystem::path dir = scratch.path() / "work";
  const unsigned int window = 3;
  const GridBoard g = deepCellBoard(10);
  const auto keeping = [&](bool ranked) {
    SlideSearch s = nestedSearch(3);
    s.ranked = ranked;
    s.threads = 2;
    s.workDir = dir.string();
    return s;
  };
  const auto windowed = [&] {
    SlideSearch s = keeping(true);
    s.threads = 3;
    s.window = window;
    s.windowFromSaved = true;
    // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
    s.keepSaved = true;
    return s;
  };
  // ranked, with the window, from the first move
  SlideSearch fresh = windowed();
  fresh.windowFromSaved = false;
  fresh.workDir.clear();
  LevelSizes freshLevels;
  freshLevels.watch(fresh);
  const std::optional<Separation> freshPath = findSlidePath(g.puz, g.pr(), *g.start, fresh);
  REQUIRE(freshPath.has_value());
  REQUIRE(fresh.rankedKeys);
  const unsigned int moves = freshPath->getMoves();
  const std::string windowFolder =
      (dir / searchName(g.puz, g.pr(), *g.start, windowed()).folder).string();

  for (const bool ranked : {false, true}) {
    const std::string fullFolder =
        (dir / searchName(g.puz, g.pr(), *g.start, keeping(ranked)).folder).string();
    REQUIRE(fullFolder != windowFolder);
    for (const unsigned int depth : {1U, 2U, 5U, moves - 1U}) {
      INFO("saved " << (ranked ? "with" : "without") << " ranked keys, stopped " << depth
                    << " moves deep");
      LevelSizes levels;
      SlideSearch first = keeping(ranked);
      first.maxDepth = depth;
      levels.watch(first);
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.outcome == SlideOutcome::Stopped);
      REQUIRE(first.saved);
      CHECK(first.rankedKeys == ranked);
      CHECK(stateMagic(fullFolder) == "BTSLSV02");
      const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);

      // made, and stopped at once to look at what it holds
      SlideSearch made = windowed();
      made.maxDepth = depth;
      std::vector<std::string> said;
      made.onLog = [&said](LogLevel, const std::string& line) { said.push_back(line); };
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
      CHECK(std::ranges::any_of(said, [&](const std::string& line) {
        return line.find(ranked ? ", linked to its files (no disk taken)"
                                : ", written again in ranked keys in ") != std::string::npos;
      }));
      REQUIRE(made.outcome == SlideOutcome::Stopped);
      CHECK(made.resumed);
      CHECK(made.convertedFrom == fullFolder);
      CHECK(made.visited == first.visited);
      CHECK(stateMagic(windowFolder) == "BTSLSV03");
      CHECK(filesIn(windowFolder) >= 2);
      CHECK(filesIn(windowFolder) <= 2 * window + 1);
      for (const auto& e : std::filesystem::directory_iterator(windowFolder)) {
        const std::string name = e.path().filename().string();
        if (name == "state.bin") {
          continue;
        }
        INFO(name);
        REQUIRE(was.contains(name));
        // linked, or written again (a file of its own)
        CHECK(std::filesystem::hard_link_count(e.path()) == (ranked ? 2U : 1U));
        CHECK((ranked ? e.file_size() == was.at(name).size : e.file_size() != 0));
      }
      CHECK(snapshot(fullFolder) == was);

      // carried on: to the path, as the search begun with the window
      SlideSearch rest = windowed();
      levels.watch(rest);
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
      REQUIRE(path.has_value());
      CHECK(rest.resumed);
      CHECK(rest.rankedKeys);
      CHECK(path->getMoves() == moves);
      checkGridPath(g, *path);
      CHECK(rest.visited == fresh.visited);
      CHECK(levels.lines == freshLevels.lines);
      CHECK(snapshot(fullFolder) == was);
      std::filesystem::remove_all(dir);
    }
  }
}

// The levels of a saved search written again in ranked keys (the test
// above) take as long as they are large, deep in a search: a stop ends the
// writing, a pause as an abort, and leaves nothing of the search with the
// window (no folder, none half made) and the saved search as it was, every
// file of it, for the next run to begin from again; and with no room on
// the disk for the levels written again, nothing is written at all
// (checkpoint B, finding 3: it could not be stopped, and looked at no disk).
TEST_CASE("sliding: a saved search's levels written again in ranked keys: a stop, and no room",
          "[sliding][cells][window][resume][parallel]") {
  const ScratchDir scratch("slideranked_recode");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = deepCellBoard(10);
  const auto keeping = [&] {
    SlideSearch s = nestedSearch(3);
    s.threads = 2;
    s.workDir = dir.string();
    return s;
  };
  const auto windowed = [&] {
    SlideSearch s = keeping();
    s.ranked = true;
    s.threads = 3;
    s.window = 3;
    s.windowFromSaved = true;
    // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
    s.keepSaved = true;
    return s;
  };
  SlideSearch fresh = windowed();
  fresh.windowFromSaved = false;
  fresh.workDir.clear();
  const std::optional<Separation> freshPath = findSlidePath(g.puz, g.pr(), *g.start, fresh);
  REQUIRE(freshPath.has_value());
  REQUIRE(fresh.rankedKeys);

  // saved without ranked keys, 6 moves deep: three levels or more at each end
  SlideSearch first = keeping();
  first.maxDepth = 6;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
  REQUIRE(first.outcome == SlideOutcome::Stopped);
  REQUIRE(first.saved);
  REQUIRE_FALSE(first.rankedKeys);
  const std::map<std::string, std::string> saved = folderFiles(dir);
  REQUIRE(saved.size() >= 5);
  // the saved search's folder alone, with what it held
  const auto untouched = [&] {
    CHECK(folderFiles(dir) == saved);
    CHECK(std::distance(std::filesystem::directory_iterator(dir),
                        std::filesystem::directory_iterator()) == 1);
  };
  const std::string written = " of the saved search is written again in ranked keys: ";

  // stopped once the first level is written again (the second sees it as it
  // begins, or among its blocks), and before any is
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    for (const bool before : {false, true}) {
      INFO((kind == StopKind::Pause ? "a pause" : "an abort")
           << (before ? " before the first level" : " after the first level"));
      const StopSource stop;
      SlideSearch made = windowed();
      made.stop = stop.token();
      SlidePhaseProgress phase;
      made.phase = &phase;
      std::atomic<std::int64_t> pickingUp{0};
      made.pickingUpSince = &pickingUp;
      std::vector<std::string> said;
      int levels = 0;
      bool told = false;
      bool searching = false;
      made.onLog = [&](LogLevel, const std::string& line) {
        said.push_back(line);
        if (line.find(written) != std::string::npos) {
          levels++;
          // told as the taking up of a saved search, no part left running
          told = pickingUp.load() != 0 && phase.phase.load() == SlidePhase::None;
          stop.request(kind);
        }
      };
      made.onDepth = [&](std::uint64_t) { searching = true; };
      if (before) {
        stop.request(kind);
      }
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
      CHECK(made.outcome == SlideOutcome::Stopped);
      CHECK(made.saved == (kind == StopKind::Pause));
      CHECK_FALSE(made.resumed);
      CHECK_FALSE(made.fromSavedRefused);
      CHECK_FALSE(made.savedUnread);
      CHECK(made.convertedFrom.empty());
      CHECK_FALSE(searching);
      CHECK(levels == (before ? 0 : 1));
      CHECK(told == !before);
      CHECK(pickingUp.load() == 0);
      CHECK(phase.phase.load() == SlidePhase::None);
      CHECK(std::ranges::any_of(said, [&](const std::string& line) {
        return line.starts_with(kind == StopKind::Pause ? "The search stopped while the levels"
                                                        : "The search was aborted while the levels") &&
               line.ends_with("nothing of that is kept, and the saved search is left as it was.");
      }));
      untouched();
    }
  }

  // no room: the search may take less disk than the levels written again
  SlideSearch tight = windowed();
  tight.diskBudget = 1;
  SlideLog tightLog;
  tightLog.watch(tight);
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, tight).has_value());
  CHECK(tight.outcome == SlideOutcome::Disk);
  CHECK(tight.fromSavedRefused);
  CHECK(tight.savedUnread);
  CHECK(tight.error.find("have to be written again in ranked keys, which takes up to ") !=
        std::string::npos);
  CHECK(tight.error.find("more than the 0.0 MB the search may use in " + dir.string()) !=
        std::string::npos);
  CHECK_FALSE(tightLog.says(written));
  untouched();

  // and with room, never stopped: carried on to the path
  SlideSearch rest = windowed();
  SlideLog log;
  log.watch(rest);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
  REQUIRE(path.has_value());
  CHECK(rest.resumed);
  CHECK(log.says(written));
  CHECK(log.says(", written again in ranked keys in "));
  CHECK(path->getMoves() == freshPath->getMoves());
  checkGridPath(g, *path);
  CHECK(rest.visited == fresh.visited);
  // the saved search that keeps every level is still as it was
  CHECK(folderFiles(dir) == saved);
}

namespace {

// The pieces of "1 to 8 Heart" (miniHeartBoard's) on four cells by three of
// 6 x 6: the heart, eight cups and `smalls` small pieces (1 to 4), two
// cells empty. Start and goal:
//   H H C C     C C C C
//   C C . C     C . C C
//   C . C C     C . H H
// The small pieces in a cup's pocket, the heart's left one and the empty
// cells. With `copies` the cups are the copies of one piece and the small
// pieces of another: a few thousand arrangements a level at 8 to 10 moves
// an end (19 moves in all with three small pieces); without, the levels
// grow by about 2.5 a move (two small pieces: 129,148 at the start end's
// level 9, 205,657 at the goal end's level 10, the ends not met).
GridBoard wideHeartBoard(bool copies, int smalls) {
  const auto without = [](int w, const std::vector<std::array<int, 2>>& pockets) {
    BoardCells cells;
    for (int cy = 0; cy < 6; cy++) {
      for (int cx = 0; cx < w; cx++) {
        const bool hole = std::ranges::any_of(pockets, [&](std::array<int, 2> p) {
          return cx >= p[0] && cx < p[0] + 4 && cy >= p[1] && cy < p[1] + 4;
        });
        if (!hole) {
          cells.emplace_back(cx, cy);
        }
      }
    }
    return cells;
  };
  const BoardCells cup = without(6, {{1, 0}});
  const BoardCells heart = without(12, {{0, 1}, {8, 1}});
  BoardCells small;
  for (int cy = 0; cy < 4; cy++) {
    for (int cx = 0; cx < 4; cx++) {
      small.emplace_back(cx, cy);
    }
  }
  std::vector<BoardCells> shapes{heart};
  std::vector<GridBoard::Place> places{{0, 0, 12, 12, true}};
  const std::array<std::array<int, 2>, 8> from = {
      {{2, 0}, {3, 0}, {0, 1}, {1, 1}, {3, 1}, {0, 2}, {2, 2}, {3, 2}}};
  const std::array<std::array<int, 2>, 8> to = {
      {{0, 2}, {3, 1}, {2, 1}, {0, 1}, {3, 0}, {2, 0}, {1, 0}, {0, 0}}};
  for (std::size_t i = 0; i < from.size(); i++) {
    shapes.push_back(cup);
    places.push_back({6 * from[i][0], 6 * from[i][1], 6 * to[i][0], 6 * to[i][1], true});
  }
  const std::array<GridBoard::Place, 4> smallPlaces = {{{13, 0, 19, 0, false},
                                                        {0, 1, 12, 13, false},
                                                        {13, 6, 7, 6, false},
                                                        {7, 12, 7, 12, false}}};
  for (int i = 0; i < smalls; i++) {
    shapes.push_back(small);
    places.push_back(smallPlaces.at(static_cast<std::size_t>(i)));
  }
  return gridBoardOf(24, 18, shapes, places, copies);
}

// A fixture's first start layout, as a solve of its problem finds it.
Assembly fixtureStart(Puzzle& puzzle, unsigned int problem) {
  Problem& pr = puzzle.getProblem(problem);
  (void)prepareForSolving(puzzle, pr);
  const SolveSetup setup =
      solveSetup(puzzle, pr, MatrixOptions{}, SolverType::Classic, SetupFlags{});
  const std::unique_ptr<Assembler> a = makeAssembler(puzzle, pr, setup.solver);
  REQUIRE(a->createMatrix(setup.matrix, StopToken()) == AssemblerError::None);
  std::optional<Assembly> found;
  (void)a->assemble(
      [&found](Assembly one) {
        found = std::move(one);
        return false;
      },
      SearchOptions{}, StopToken{});
  REQUIRE(found.has_value());
  return *std::move(found);
}

// The keys of a level file of the relaxed puzzle, as it holds them.
std::vector<std::uint64_t> relaxedKeysOf(const std::filesystem::path& file) {
  levels::KeySet<std::uint64_t> set;
  REQUIRE(set.open(file));
  std::vector<std::uint64_t> keys;
  {
    levels::KeySet<std::uint64_t>::Cursor at(set, 0);
    std::uint64_t k = 0;
    while (at.next(k)) {
      keys.push_back(k);
    }
    CHECK_FALSE(at.failed());
  }
  CHECK(keys.size() == set.size());
  set.keepFile();
  return keys;
}

// The level files of the saved search in `folder` that keeps every level,
// for each end (the start end's first) by level.
std::array<std::vector<std::filesystem::path>, 2> savedLevelFiles(
    const std::filesystem::path& folder) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  REQUIRE(st.window == 0);
  REQUIRE(st.bidirectional);
  std::array<std::vector<std::filesystem::path>, 2> out;
  for (int i = 0; i < 2; i++) {
    const sliding::detail::SavedSide& side = st.side[i];
    std::vector<std::filesystem::path>& files = out.at(static_cast<std::size_t>(i));
    files.resize(side.depth + 1);
    files[side.depth] = sliding::detail::levelPath(folder, st, i, sliding::detail::SavedLevel::Cur);
    if (side.depth >= 1) {
      files[side.depth - 1] =
          sliding::detail::levelPath(folder, st, i, sliding::detail::SavedLevel::Prev);
    }
    for (std::size_t k = 0; k < side.stored.size(); k++) {
      // (an end at its first level keeps it as its newest too)
      REQUIRE(side.stored[k].first <= side.depth);
      files[side.stored[k].first] = sliding::detail::storedPath(folder, st, i, k);
    }
    for (const std::filesystem::path& f : files) {
      REQUIRE(std::filesystem::is_regular_file(f));
    }
  }
  return out;
}

// What the levels written again relaxed came to.
struct RecodedTally {
  int boards = 0;
  int levels = 0;
  // levels whose relaxed arrangements were fewer than the board's
  int fewer = 0;
  std::uint64_t board = 0;
  std::uint64_t relaxed = 0;
  // levels of the same search saved in ranked keys made relaxed in one
  // pass, and those of them that are the sorted rewrite's file to the byte
  int onePass = 0;
  int sameBytes = 0;
};

// A file's bytes (defined below).
std::string bytesOf(const std::filesystem::path& file);

// A full search of the board saved `depth` moves deep (0: a move short of
// its fewest), each level of both ends written again in the relaxed
// puzzle's keys (recodeLevel) on each of `threads`, in `budget` bytes of
// memory: each file holds exactly the oracle's level told relaxed
// (checkSlideCarriedOn, cut at the saved search's depths), sorted, each
// once; and in ranked keys, as many arrangements as the board's level, as
// ever. The saved search's files are only read.
//
// And the same search saved in ranked keys (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md,
// stage 11): each of its levels made relaxed in one pass (relaxedLevel: each
// rank divided, equal neighbors dropped) is the oracle's set too, and, byte
// for byte, the file the sorted rewrite makes on one thread of the same
// level saved in the other keys.
void recodedAsOracle(const Puzzle& puz, const Problem& pr, const Assembly& start, int grid,
                     unsigned int depth, const std::vector<unsigned int>& threads,
                     std::uint64_t budget, const std::filesystem::path& dir, RecodedTally& t) {
  const std::filesystem::path work = dir / "work";
  const std::filesystem::path out = dir / "out";
  std::filesystem::remove_all(work);
  std::filesystem::remove_all(out);
  std::filesystem::create_directories(out);
  const SlideSearch base = nestedSearch(grid);
  if (depth == 0) {
    SlideCarriedAsk ask;
    ask.limit = 2000000;
    const SlideCarriedCheck c = checkSlideCarriedOn(puz, pr, start, base, ask);
    REQUIRE(c.checked);
    REQUIRE(c.fewestBoard.has_value());
    REQUIRE(*c.fewestBoard >= 2);
    depth = *c.fewestBoard - 1;
  }
  SlideSearch full = base;
  full.workDir = work.string();
  full.maxDepth = depth;
  full.threads = 2;
  CHECK_FALSE(findSlidePath(puz, pr, start, full).has_value());
  REQUIRE(full.outcome == SlideOutcome::Stopped);
  REQUIRE(full.saved);
  REQUIRE_FALSE(full.rankedKeys);
  REQUIRE_FALSE(full.relaxedSearch);
  const std::filesystem::path folder = work / searchName(puz, pr, start, full).folder;
  const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(folder);
  const std::map<std::string, FileSnapshot> was = snapshot(folder);

  SlideCarriedAsk ask;
  ask.limit = 4000000;
  ask.fewest = false;
  ask.steps = 1;
  ask.keepSets = true;
  ask.cuts.push_back({static_cast<unsigned int>(files[0].size() - 1),
                      static_cast<unsigned int>(files[1].size() - 1)});
  const SlideCarriedCheck c = checkSlideCarriedOn(puz, pr, start, base, ask);
  REQUIRE(c.checked);
  REQUIRE(c.runs.size() == 1);
  REQUIRE(c.runs[0].refused.empty());
  t.boards++;
  // every level of both ends, the start end's first, each to a file of its own
  std::vector<std::pair<std::filesystem::path, std::filesystem::path>> asked;
  std::vector<const std::vector<std::uint64_t>*> told;
  std::vector<std::uint64_t> boardSizes;
  for (int end = 0; end < 2; end++) {
    const std::vector<std::filesystem::path>& levelsOf = files.at(static_cast<std::size_t>(end));
    const SlideCarriedEnd& oracle = end == 0 ? c.runs[0].start : c.runs[0].goal;
    const std::vector<std::uint64_t>& sizes = end == 0 ? c.boardStart : c.boardGoal;
    REQUIRE(oracle.told.size() == levelsOf.size());
    REQUIRE(sizes.size() >= levelsOf.size());
    for (std::size_t level = 0; level < levelsOf.size(); level++) {
      asked.emplace_back(levelsOf[level], out / ((end == 0 ? "start-" : "goal-") +
                                                 std::to_string(level) + ".keys"));
      told.push_back(&oracle.told[level]);
      boardSizes.push_back(sizes[level]);
    }
  }
  for (const unsigned int n : threads) {
    INFO(n << " threads");
    SlideSearch s = base;
    s.threads = n;
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(puz, pr, start, s, asked, true, budget);
    REQUIRE(made.has_value());
    REQUIRE(made->size() == asked.size());
    for (std::size_t i = 0; i < asked.size(); i++) {
      INFO(asked[i].second.filename().string());
      const std::vector<std::uint64_t> keys = relaxedKeysOf(asked[i].second);
      CHECK(keys == *told[i]);
      CHECK(std::ranges::adjacent_find(keys, std::greater_equal<>()) == keys.end());
      CHECK((*made)[i].arrangements == keys.size());
      CHECK((*made)[i].bytes == std::filesystem::file_size(asked[i].second));
      // the runs went with the level
      std::filesystem::path runs = asked[i].second;
      runs += ".runs";
      CHECK_FALSE(std::filesystem::exists(runs));
      std::filesystem::remove(asked[i].second);
    }
  }
  for (std::size_t i = 0; i < asked.size(); i++) {
    t.levels++;
    t.fewer += told[i]->size() < boardSizes[i] ? 1 : 0;
    t.board += boardSizes[i];
    t.relaxed += told[i]->size();
  }
  // in ranked keys: the board's arrangements, every one, as ever
  SlideSearch s = base;
  s.threads = threads.back();
  const Result<std::vector<sliding::detail::RecodedLevel>> ranked =
      sliding::detail::recodeSavedLevels(puz, pr, start, s, asked, false, budget);
  REQUIRE(ranked.has_value());
  REQUIRE(ranked->size() == asked.size());
  for (std::size_t i = 0; i < asked.size(); i++) {
    CHECK((*ranked)[i].arrangements == boardSizes[i]);
    std::filesystem::remove(asked[i].second);
  }

  // the same search saved in ranked keys, level for level, in one pass
  {
    INFO("saved in ranked keys, each level in one pass");
    const std::filesystem::path rankedWork = dir / "work-ranked";
    std::filesystem::remove_all(rankedWork);
    SlideSearch saved = base;
    saved.ranked = true;
    saved.workDir = rankedWork.string();
    saved.maxDepth = depth;
    saved.threads = 2;
    CHECK_FALSE(findSlidePath(puz, pr, start, saved).has_value());
    REQUIRE(saved.outcome == SlideOutcome::Stopped);
    REQUIRE(saved.saved);
    REQUIRE(saved.rankedKeys);
    const std::filesystem::path rankedFolder = rankedWork / searchName(puz, pr, start, saved).folder;
    REQUIRE(rankedFolder.filename() != folder.filename());
    const std::array<std::vector<std::filesystem::path>, 2> rankedFiles =
        savedLevelFiles(rankedFolder);
    REQUIRE(rankedFiles[0].size() == files[0].size());
    REQUIRE(rankedFiles[1].size() == files[1].size());
    const std::map<std::string, FileSnapshot> rankedWas = snapshot(rankedFolder);
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> once;
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> sorted;
    for (std::size_t i = 0; i < asked.size(); i++) {
      const std::size_t inStart = files[0].size();
      const std::filesystem::path& from =
          i < inStart ? rankedFiles[0][i] : rankedFiles[1][i - inStart];
      std::filesystem::path one = asked[i].second;
      one += ".once";
      once.emplace_back(from, one);
      std::filesystem::path again = asked[i].second;
      again += ".sorted";
      sorted.emplace_back(asked[i].first, again);
    }
    SlideSearch one = base;
    one.threads = 1;
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(puz, pr, start, one, once, true, budget, true);
    REQUIRE(made.has_value());
    REQUIRE(made->size() == once.size());
    const Result<std::vector<sliding::detail::RecodedLevel>> rewritten =
        sliding::detail::recodeSavedLevels(puz, pr, start, one, sorted, true, budget);
    REQUIRE(rewritten.has_value());
    for (std::size_t i = 0; i < once.size(); i++) {
      INFO(once[i].second.filename().string());
      const std::vector<std::uint64_t> keys = relaxedKeysOf(once[i].second);
      CHECK(keys == *told[i]);
      CHECK((*made)[i].arrangements == keys.size());
      CHECK((*made)[i].sourceArrangements == boardSizes[i]);
      CHECK((*made)[i].bytes == std::filesystem::file_size(once[i].second));
      CHECK((*made)[i].arrangements == (*rewritten)[i].arrangements);
      const bool same = bytesOf(once[i].second) == bytesOf(sorted[i].second);
      CHECK(same);
      t.onePass++;
      t.sameBytes += same ? 1 : 0;
      // no runs were made
      std::filesystem::path runs = once[i].second;
      runs += ".runs";
      CHECK_FALSE(std::filesystem::exists(runs));
      std::filesystem::remove(once[i].second);
      std::filesystem::remove(sorted[i].second);
    }
    CHECK(snapshot(rankedFolder) == rankedWas);
    std::filesystem::remove_all(rankedWork);
  }
  CHECK(snapshot(folder) == was);
  std::filesystem::remove_all(work);
}

// recodedAsOracle on a board of the tests.
void recodedAsOracleOf(const GridBoard& g, int grid, unsigned int depth,
                       const std::vector<unsigned int>& threads, std::uint64_t budget,
                       const std::filesystem::path& dir, RecodedTally& t) {
  recodedAsOracle(g.puz, g.pr(), *g.start, grid, depth, threads, budget, dir, t);
}

}  // namespace

// The levels of the board's full search written again in the relaxed
// puzzle's keys (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 2), the switch's
// first step: a level told relaxed holds fewer arrangements than the
// board's where a small piece alone in a cell was at two of its stops, and
// recodeLevel, which insisted on as many, merges them once. Every level of
// both ends on cell boards with one and two empty cells, with and without
// copies, with and without a path, and the fixture of the relaxed puzzle,
// on 1, 2 and 8 threads, against the oracle's sets. A stop before anything
// is written leaves nothing, and the saved search as it was; a key the
// relaxed model cannot tell is refused as it is in ranked keys.
TEST_CASE("sliding: a saved level is written again in the relaxed puzzle's keys",
          "[sliding][cells][window][carry][parallel]") {
  const ScratchDir scratch("sliderelaxed_recode");
  const std::vector<unsigned int> threads = {1, 2, 8};
  const std::uint64_t budget = std::uint64_t{64} << 20;
  RecodedTally t;
  {
    INFO("walked cell board 4 (one empty cell)");
    recodedAsOracleOf(walkedCellBoard(4, 8), 3, 0, threads, budget, scratch.path(), t);
  }
  {
    INFO("walked cell board 125 (two empty cells)");
    recodedAsOracleOf(walkedCellBoard(125, 8), 3, 0, threads, budget, scratch.path(), t);
  }
  {
    INFO("cell board 4");
    recodedAsOracleOf(cellBoard(4, true), 3, 0, threads, budget, scratch.path(), t);
  }
  {
    INFO("cell board 14 (no path)");
    recodedAsOracleOf(cellBoard(14, true), 3, 12, threads, budget, scratch.path(), t);
  }
  {
    INFO("mini heart 1");
    recodedAsOracleOf(miniHeartBoard(1, 4), 6, 0, threads, budget, scratch.path(), t);
  }
  {
    INFO("mini heart 3 with copies");
    recodedAsOracleOf(miniHeartBoard(3, 4, true), 6, 0, threads, budget, scratch.path(), t);
  }
  {
    INFO("two-stop unit");
    recodedAsOracleOf(twoStopUnitBoard(true), 3, 0, threads, budget, scratch.path(), t);
  }
  {
    // levels of several blocks: more than one thread's runs, merged
    INFO("wide heart with copies");
    recodedAsOracleOf(wideHeartBoard(true, 3), 6, 14, threads, budget, scratch.path(), t);
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    recodedAsOracle(heart, heart.getProblem(0), start, 6, 0, threads, budget, scratch.path(), t);
  }
  WARN("written again relaxed: " << t.boards << " boards, " << t.levels << " levels, " << t.fewer
                                 << " of them with fewer arrangements than the board's; "
                                 << t.relaxed << " arrangements of " << t.board);
  CHECK(t.boards == 9);
  CHECK(t.fewer >= 10);
  CHECK(t.relaxed < t.board);
  // (stage 11) every level, from ranked keys in one pass: the sorted
  // rewrite's file
  CHECK(t.onePass == t.levels);
  CHECK(t.sameBytes == t.levels);

  // a stop before anything is written, a pause as an abort: nothing left,
  // the saved level as it was
  const GridBoard g = wideHeartBoard(true, 3);
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path out = scratch.path() / "out";
  std::filesystem::remove_all(out);
  std::filesystem::create_directories(out);
  SlideSearch full = nestedSearch(6);
  full.workDir = work.string();
  full.maxDepth = 14;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
  REQUIRE(full.saved);
  const std::filesystem::path folder = work / searchName(g.puz, g.pr(), *g.start, full).folder;
  const std::filesystem::path level = savedLevelFiles(folder)[1].back();
  const std::map<std::string, FileSnapshot> was = snapshot(folder);
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    INFO((kind == StopKind::Pause ? "a pause" : "an abort"));
    const StopSource stop;
    stop.request(kind);
    SlideSearch s = nestedSearch(6);
    s.threads = 2;
    s.stop = stop.token();
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, s,
                                           {{level, out / "relaxed.keys"}}, true, budget);
    REQUIRE_FALSE(made.has_value());
    CHECK(made.error().code == Errc::InvalidState);
    CHECK(std::filesystem::is_empty(out));
    CHECK(snapshot(folder) == was);
  }

  // a file the relaxed model cannot tell (every piece at its first
  // position, on one another): refused, as in ranked keys
  {
    levels::KeySet<std::uint64_t> bad;
    REQUIRE(bad.create(out / "bad.keys"));
    REQUIRE(bad.add(0));
    REQUIRE(bad.finish());
    bad.keepFile();
  }
  for (const bool relaxed : {true, false}) {
    INFO((relaxed ? "relaxed" : "ranked"));
    SlideSearch s = nestedSearch(6);
    s.threads = 2;
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, s,
                                           {{out / "bad.keys", out / "made.keys"}}, relaxed, budget);
    REQUIRE_FALSE(made.has_value());
    CHECK(made.error().code == Errc::InvalidArgument);
    CHECK(made.error().message == "it holds an arrangement the ranked keys cannot tell");
    CHECK_FALSE(std::filesystem::exists(out / "made.keys"));
    CHECK_FALSE(std::filesystem::exists(out / "made.keys.runs"));
  }
  std::filesystem::remove_all(work);
}

// The same on levels of a hundred thousand arrangements and more: on one
// thread in the least memory a level is written in (a piece of 65,536 keys,
// so the goal end's level 10, 205,657 arrangements, in two runs or more,
// merged), and on 8 threads in plenty (a run each), the same files; the
// levels the oracle can afford (8 moves an end: it makes three levels past
// the cut) its sets. And stopped while a level is written (a pause, an
// abort, once its first keys are read): nothing of it left, the saved
// search as it was.
TEST_CASE("sliding: a large saved level is written again in the relaxed puzzle's keys",
          "[sliding][cells][window][carry][parallel][slow]") {
  const ScratchDir scratch("sliderelaxed_recode_large");
  const GridBoard g = wideHeartBoard(false, 2);
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path out = scratch.path() / "out";
  std::filesystem::create_directories(out);
  // the start end 9 moves deep, the goal end 10
  SlideSearch full = nestedSearch(6);
  full.workDir = work.string();
  full.maxDepth = 19;
  full.threads = 4;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
  REQUIRE(full.outcome == SlideOutcome::Stopped);
  REQUIRE(full.saved);
  const std::filesystem::path folder = work / searchName(g.puz, g.pr(), *g.start, full).folder;
  const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(folder);
  REQUIRE(files[0].size() == 10);
  REQUIRE(files[1].size() == 11);
  const std::map<std::string, FileSnapshot> was = snapshot(folder);

  const unsigned int cut = 8;
  SlideCarriedAsk ask;
  ask.limit = 4000000;
  ask.fewest = false;
  ask.steps = 1;
  ask.keepSets = true;
  ask.cuts.push_back({cut, cut});
  const SlideCarriedCheck c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, nestedSearch(6), ask);
  REQUIRE(c.checked);
  REQUIRE(c.runs.size() == 1);
  REQUIRE(c.runs[0].refused.empty());

  std::vector<std::pair<std::filesystem::path, std::filesystem::path>> asked;
  std::vector<const std::vector<std::uint64_t>*> told;
  for (int end = 0; end < 2; end++) {
    const std::vector<std::filesystem::path>& levelsOf = files.at(static_cast<std::size_t>(end));
    const SlideCarriedEnd& oracle = end == 0 ? c.runs[0].start : c.runs[0].goal;
    REQUIRE(oracle.told.size() == cut + 1);
    for (std::size_t level = 0; level < levelsOf.size(); level++) {
      asked.emplace_back(levelsOf[level], out / ((end == 0 ? "start-" : "goal-") +
                                                 std::to_string(level) + ".keys"));
      told.push_back(level <= cut ? &oracle.told[level] : nullptr);
    }
  }
  const auto written = [&](unsigned int threads, std::uint64_t budget, bool relaxed) {
    SlideSearch s = nestedSearch(6);
    s.threads = threads;
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, s, asked, relaxed, budget);
    REQUIRE(made.has_value());
    REQUIRE(made->size() == asked.size());
    std::vector<std::vector<std::uint64_t>> keys;
    for (std::size_t i = 0; i < asked.size(); i++) {
      keys.push_back(relaxedKeysOf(asked[i].second));
      CHECK((*made)[i].arrangements == keys.back().size());
      std::filesystem::remove(asked[i].second);
    }
    return keys;
  };
  // the board's arrangements, each level's: in ranked keys every one
  const std::vector<std::vector<std::uint64_t>> board = written(8, std::uint64_t{64} << 20, false);
  const std::vector<std::vector<std::uint64_t>> least = written(1, 1, true);
  const std::vector<std::vector<std::uint64_t>> many = written(8, std::uint64_t{64} << 20, true);
  std::uint64_t large = 0;
  for (std::size_t i = 0; i < asked.size(); i++) {
    INFO(asked[i].second.filename().string());
    CHECK(least[i] == many[i]);
    CHECK(std::ranges::adjacent_find(least[i], std::greater_equal<>()) == least[i].end());
    CHECK(!least[i].empty());
    CHECK(least[i].size() <= board[i].size());
    if (told[i] != nullptr) {
      CHECK(least[i] == *told[i]);
    }
    large += board[i].size() > 2 * std::uint64_t{65536} ? 1 : 0;
  }
  CHECK(large >= 1);
  CHECK(least.back().size() < board.back().size());
  CHECK(snapshot(folder) == was);

  const std::filesystem::path level = files[1].back();
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    INFO((kind == StopKind::Pause ? "a pause" : "an abort"));
    // the stop comes from another thread once the first keys are read; a
    // level written whole before it is heard is tried again
    int stopped = 0;
    for (int tries = 0; tries < 20 && stopped == 0; tries++) {
      const StopSource stop;
      SlidePhaseProgress phase;
      SlideSearch s = nestedSearch(6);
      s.threads = 1;
      s.stop = stop.token();
      s.phase = &phase;
      std::atomic<bool> ended{false};
      std::thread watch([&] {
        while (phase.done.load() == 0 && !ended.load()) {
          std::this_thread::yield();
        }
        stop.request(kind);
      });
      const Result<std::vector<sliding::detail::RecodedLevel>> made =
          sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, s,
                                             {{level, out / "relaxed.keys"}}, true, 1);
      ended.store(true);
      watch.join();
      if (made) {
        std::filesystem::remove(out / "relaxed.keys");
        continue;
      }
      stopped++;
      CHECK(made.error().code == Errc::InvalidState);
    }
    CHECK(stopped == 1);
    CHECK(std::filesystem::is_empty(out));
    CHECK(snapshot(folder) == was);
  }
  std::filesystem::remove_all(work);
}

namespace {

// The search Efficiency mode makes of a start on a grid of `grid`
// (slideSearchFor: a window of three levels, ranked keys, the relaxed
// puzzle, levels in parts as the disk needs), in `dir`; with `fromSaved`,
// asked to begin from a saved search that keeps every level (Continue's
// "carry on in Efficiency mode").
SlideSearch efficiencySearch(int grid, const std::filesystem::path& dir, bool fromSaved) {
  SlidingOptions o;
  o.nested = true;
  o.grid = grid;
  o.efficiency = true;
  o.windowFromSaved = fromSaved;
  o.workDir = dir.string();
  SlideSearch s = slideSearchFor(o, grid);
  s.threads = 3;
  // The saved search it is made from is kept, for the tests to look at it
  // after and to make the search from it again (SlideSettings::keepSaved);
  // the cases of the deletion turn this off.
  s.keepSaved = true;
  return s;
}

// A file's bytes.
std::string bytesOf(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::ostringstream all;
  all << in.rdbuf();
  return all.str();
}

// What the folder of a search in the relaxed puzzle's keys holds, by what
// it means: its state.bin's bytes, and the keys of each level file (a
// file's bytes differ from run to run with the threads that wrote it).
struct RelaxedFolder {
  std::string state;
  std::map<std::string, std::vector<std::uint64_t>> levels;
  bool operator==(const RelaxedFolder&) const = default;
};

RelaxedFolder relaxedFolder(const std::filesystem::path& folder) {
  RelaxedFolder out;
  for (const auto& e : std::filesystem::directory_iterator(folder)) {
    const std::string name = e.path().filename().string();
    REQUIRE(e.is_regular_file());
    if (name == "state.bin") {
      out.state = bytesOf(e.path());
    } else {
      out.levels[name] = relaxedKeysOf(e.path());
    }
  }
  return out;
}

// state.bin of a search with a window of levels, written here field by
// field, not by writeState: as BTSLSV03 holds it, or with `carried` as
// BTSLSV08 does (each end's cut and wall after the ends, then what the
// saved search had visited, then the count of offload folders, none, and
// last, where there is one, the saved search still to be deleted: a byte of
// 1, its name, its ends' depths and what it had visited). What a switch
// must write, byte for byte.
std::string windowStateBytes(const sliding::detail::SavedSearch& st, bool carried) {
  std::string out = carried ? "BTSLSV08" : "BTSLSV03";
  const auto put = [&out](const auto& v) {
    out.append(reinterpret_cast<const char*>(&v), sizeof(v));
  };
  const auto putString = [&](const std::string& s) {
    put(static_cast<std::uint32_t>(s.size()));
    out.append(s);
  };
  const auto putLevels = [&](const std::vector<std::pair<unsigned int, std::string>>& levels) {
    put(static_cast<std::uint32_t>(levels.size()));
    for (const auto& [level, name] : levels) {
      put(static_cast<std::uint32_t>(level));
      putString(name);
    }
  };
  put(st.problemKey);
  put(st.searchKey);
  put(st.visited);
  put(st.oneWayRepeats);
  put(static_cast<std::uint32_t>(st.interval));
  put(static_cast<std::uint32_t>(st.fileNumber));
  put(static_cast<std::uint8_t>(st.nested ? 1 : 0));
  put(static_cast<std::uint8_t>(st.bidirectional ? 1 : 0));
  put(static_cast<std::uint32_t>(st.window));
  put(st.windowEdgeRepeats);
  for (const sliding::detail::SavedSide& s : st.side) {
    put(static_cast<std::uint32_t>(s.depth));
    putString(s.prev);
    putString(s.cur);
    putLevels(s.stored);
  }
  if (carried) {
    for (const sliding::detail::SavedSide& s : st.side) {
      put(static_cast<std::uint32_t>(s.carriedFrom));
      putLevels(s.wall);
    }
    put(st.carriedVisited);
    put(std::uint32_t{0});
    if (st.source.toFree) {
      put(std::uint8_t{1});
      put(st.source.searchKey);
      put(static_cast<std::uint32_t>(st.source.depth[0]));
      put(static_cast<std::uint32_t>(st.source.depth[1]));
      put(st.source.visited);
    }
  }
  return out;
}

// The key a search folder is named by ("slide-<16 hex digits>").
std::uint64_t folderKey(const std::filesystem::path& folder) {
  const std::string name = folder.filename().string();
  REQUIRE(name.starts_with("slide-"));
  return std::stoull(name.substr(6), nullptr, 16);
}

// The state a search with a window of `window` levels and the name of
// `folder` begins with when it is made from the saved search `full`, which
// keeps every level, worked out here from that search's own state: each
// end's newest two levels, the window's before them, and with `wallLevels`
// (above 0: carried on as the relaxed puzzle's) the levels below those, so
// many an end in all, as its wall, and its depth as its cut.
sliding::detail::SavedSearch windowStateFrom(const std::filesystem::path& full,
                                             const std::filesystem::path& folder,
                                             unsigned int window, unsigned int wallLevels) {
  sliding::detail::SavedSearch f;
  REQUIRE(sliding::detail::readState(full, f, true));
  sliding::detail::SavedSearch w;
  w.problemKey = f.problemKey;
  w.searchKey = folderKey(folder);
  w.visited = f.visited;
  w.oneWayRepeats = f.oneWayRepeats;
  w.interval = 1;
  w.fileNumber = f.fileNumber;
  w.nested = true;
  w.bidirectional = true;
  w.window = window;
  for (int i = 0; i < 2; i++) {
    const sliding::detail::SavedSide& from = f.side[i];
    sliding::detail::SavedSide& to = w.side[i];
    to.depth = from.depth;
    to.prev = from.prev;
    to.cur = from.cur;
    to.carriedFrom = wallLevels != 0 ? from.depth : 0;
    w.carriedVisited = wallLevels != 0 ? f.visited : 0;
    for (const auto& [level, name] : from.stored) {
      // (the newest two are prev and cur)
      if (level + 2 > from.depth) {
        continue;
      }
      if (level + window > from.depth) {
        to.stored.emplace_back(level, name);
      } else if (level + wallLevels > from.depth) {
        to.wall.emplace_back(level, name);
      }
    }
    std::ranges::sort(to.stored);
    std::ranges::sort(to.wall);
  }
  return w;
}

// What the switches of a board came to.
struct CarriedTally {
  int switches = 0;
  // the level files written again, those of them of a wall, and the ends
  // that were not as deep as their wall asks
  int levels = 0;
  int wall = 0;
  int shallow = 0;
  // and those deeper than it, the guard's level and a level below it kept
  int deep = 0;
};

// A full search of the board saved `depth` moves deep (0: a move short of
// its fewest) and carried on in Efficiency mode (windowFromSaved), stopped
// at once: the folder made has the name of the Efficiency mode search of
// the start; its state is the one worked out here from the saved search's,
// byte for byte (BTSLSV08: each end's cut its depth, the wall the levels
// below the window, the empty cells + 3 + `wallExtra` an end in all, or
// every level of an end not that deep); each file it names holds exactly
// the oracle's level told relaxed (checkSlideCarriedOn), written again, no
// link; nothing else is in it. The saved search is as it was: names, bytes,
// modification times. Carried on again it is its own saved search (what it
// then makes: carriedOnAsOracle).
void carriedAsOracle(const Puzzle& puz, const Problem& pr, const Assembly& start, int grid,
                     const std::vector<unsigned int>& depths, unsigned int wallExtra,
                     const std::filesystem::path& dir, CarriedTally& t, unsigned int window = 3) {
  const SlideSearch base = nestedSearch(grid);
  // (a window asked for with the mode is kept: SlidingOptions::efficiency)
  const auto mode = [&](bool fromSaved) {
    SlideSearch s = efficiencySearch(grid, dir, fromSaved);
    s.window = window;
    return s;
  };
  const SlideSearchName name = searchName(puz, pr, start, mode(false));
  REQUIRE(name.relaxed);
  CHECK(searchName(puz, pr, start, mode(true)).folder == name.folder);
  const std::filesystem::path carried = dir / name.folder;
  for (unsigned int depth : depths) {
    if (depth == 0) {
      SlideCarriedAsk whole;
      whole.limit = 4000000;
      const SlideCarriedCheck board = checkSlideCarriedOn(puz, pr, start, base, whole);
      REQUIRE(board.checked);
      REQUIRE(board.fewestBoard.has_value());
      REQUIRE(*board.fewestBoard >= 2);
      depth = *board.fewestBoard - 1;
    }
    INFO("saved " << depth << " moves deep");
    std::filesystem::remove_all(dir);
    SlideSearch full = base;
    full.workDir = dir.string();
    full.maxDepth = depth;
    full.threads = 2;
    CHECK_FALSE(findSlidePath(puz, pr, start, full).has_value());
    REQUIRE(full.outcome == SlideOutcome::Stopped);
    REQUIRE(full.saved);
    REQUIRE_FALSE(full.rankedKeys);
    const std::filesystem::path fullFolder = dir / searchName(puz, pr, start, full).folder;
    REQUIRE(fullFolder != carried);
    REQUIRE(stateMagic(fullFolder) == "BTSLSV02");
    const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(fullFolder);
    const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
    const unsigned int cuts[2] = {static_cast<unsigned int>(files[0].size() - 1),
                                  static_cast<unsigned int>(files[1].size() - 1)};

    SlideCarriedAsk ask;
    ask.limit = 4000000;
    ask.fewest = false;
    ask.steps = 1;
    ask.keepSets = true;
    ask.cuts.push_back({cuts[0], cuts[1]});
    const SlideCarriedCheck c = checkSlideCarriedOn(puz, pr, start, base, ask);
    REQUIRE(c.checked);
    REQUIRE(c.runs.size() == 1);
    REQUIRE(c.runs[0].refused.empty());
    // the levels an end takes: those its first level can come back to (the
    // empty cells and three), and `wallExtra` more
    const unsigned int wallLevels = c.emptyCells + 3 + wallExtra;
    INFO(wallLevels << " levels an end");

    // made, and stopped at once (at the depth it is made at)
    SlideSearch made = mode(true);
    made.wallExtra = wallExtra;
    made.maxDepth = depth;
    SlideLog log;
    log.watch(made);
    CHECK_FALSE(findSlidePath(puz, pr, start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    CHECK(made.resumed);
    CHECK(made.saved);
    CHECK(made.relaxedSearch);
    CHECK(made.convertedFrom == fullFolder.string());
    CHECK(made.visited == full.visited);
    CHECK(made.depth == depth);
    CHECK(log.says("is carried on as the relaxed puzzle's search with a window of " +
                   std::to_string(window) + " levels in " + carried.string() + ", from move " +
                   std::to_string(depth) + ": "));
    CHECK(log.says(". The saved search that keeps every level is left as it was."));
    CHECK_FALSE(log.says("ranked keys in"));
    t.switches++;

    // the folder: the Efficiency mode search's, and nothing half made
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string(), name.folder});
    // its state, byte for byte what the saved search's state gives
    const sliding::detail::SavedSearch expected =
        windowStateFrom(fullFolder, carried, window, wallLevels);
    CHECK(bytesOf(carried / "state.bin") == windowStateBytes(expected, true));
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    CHECK(st.window == window);
    CHECK(st.offloadDirs.empty());
    CHECK_FALSE(st.met);
    std::size_t named = 0;
    for (int i = 0; i < 2; i++) {
      INFO((i == 0 ? "the start end" : "the goal end"));
      const sliding::detail::SavedSide& side = st.side[i];
      const std::vector<std::filesystem::path>& levelsOf = files.at(static_cast<std::size_t>(i));
      const SlideCarriedEnd& oracle = i == 0 ? c.runs[0].start : c.runs[0].goal;
      const unsigned int d = cuts[i];
      REQUIRE(oracle.told.size() == d + 1);
      CHECK(side.depth == d);
      CHECK(side.carriedFrom == d);
      // the levels taken, the newest first: d and d - 1, the window's, the wall
      std::vector<std::pair<unsigned int, std::string>> taken;
      taken.emplace_back(d, side.cur);
      if (d >= 1) {
        taken.emplace_back(d - 1, side.prev);
      } else {
        CHECK(side.prev.empty());
      }
      // the window's levels before those two, then the wall's below the
      // window, each the oldest first, to the levels an end takes in all
      const unsigned int inWindow = std::min(window, d + 1);
      const unsigned int all = std::min(std::max(window, wallLevels), d + 1);
      CHECK(side.stored.size() == inWindow - std::min(2U, d + 1));
      for (std::size_t k = 0; k < side.stored.size(); k++) {
        CHECK(side.stored[k].first == d + 1 - inWindow + k);
        taken.push_back(side.stored[k]);
      }
      CHECK(side.wall.size() == all - inWindow);
      for (std::size_t k = 0; k < side.wall.size(); k++) {
        CHECK(side.wall[k].first == d + 1 - all + k);
        taken.push_back(side.wall[k]);
      }
      CHECK(taken.size() == all);
      t.shallow += d + 1 < wallLevels ? 1 : 0;
      t.deep += d + 1 > wallLevels ? 1 : 0;
      t.wall += static_cast<int>(side.wall.size());
      for (const auto& [level, file] : taken) {
        INFO("level " << level << ", " << file);
        // the saved search's own name for the level, a file of its own here
        CHECK(file == levelsOf[level].filename().string());
        REQUIRE(std::filesystem::is_regular_file(carried / file));
        CHECK(std::filesystem::hard_link_count(carried / file) == 1);
        CHECK(std::filesystem::hard_link_count(levelsOf[level]) == 1);
        const std::vector<std::uint64_t> keys = relaxedKeysOf(carried / file);
        CHECK(keys == oracle.told[level]);
        CHECK(std::ranges::adjacent_find(keys, std::greater_equal<>()) == keys.end());
        named++;
        t.levels++;
      }
    }
    CHECK(filesIn(carried) == named + 1);
    CHECK(snapshot(fullFolder) == was);
    // each level told as it was written, the oldest first (by how far it
    // lies below its end's newest: a stop loses the least), the wall's
    // named as such
    {
      const std::lock_guard<std::mutex> lock(log.m);
      std::size_t told = 0;
      unsigned int before = std::max(window, wallLevels);
      for (const std::string& line : log.lines) {
        if (line.find(" is written again in the relaxed puzzle's keys: ") == std::string::npos) {
          continue;
        }
        INFO(line);
        unsigned int level = 0;
        char end[8] = {};
        REQUIRE(std::sscanf(line.c_str(), "Level %u of the %5s end", &level, end) == 2);
        const unsigned int d = cuts[std::string(end) == "start" ? 0 : 1];
        REQUIRE(level <= d);
        CHECK(d - level <= before);
        before = d - level;
        CHECK((line.find(", for the wall)") != std::string::npos) == (d - level >= window));
        told++;
        CHECK(line.ends_with("(" + std::to_string(told) + " of " + std::to_string(named) +
                             " levels)."));
      }
      CHECK(told == named);
      CHECK(before == 0);
    }

    // Carried on, with the mode alone or asked to begin from the saved
    // search again: its own saved search now, taken up as any is (stopped
    // at once again, at its depth: it stays as it is).
    const std::map<std::string, FileSnapshot> held = snapshot(carried);
    for (const bool fromSaved : {false, true}) {
      INFO((fromSaved ? "carried on with windowFromSaved" : "carried on with the mode alone"));
      SlideSearch rest = mode(fromSaved);
      rest.wallExtra = wallExtra;
      rest.maxDepth = depth;
      CHECK_FALSE(findSlidePath(puz, pr, start, rest).has_value());
      CHECK(rest.outcome == SlideOutcome::Stopped);
      CHECK(rest.resumed);
      CHECK(rest.saved);
      CHECK_FALSE(rest.savedUnread);
      CHECK_FALSE(rest.fromSavedRefused);
      CHECK(rest.convertedFrom.empty());
      CHECK(rest.wallRepeats.empty());
      CHECK(rest.visited == full.visited);
      CHECK(rest.depth == depth);
      std::map<std::string, FileSnapshot> now = snapshot(carried);
      // (state.bin is written again, the same)
      REQUIRE(now.contains("state.bin"));
      CHECK(now.at("state.bin").bytes == held.at("state.bin").bytes);
      now.at("state.bin") = held.at("state.bin");
      CHECK(now == held);
      CHECK(snapshot(fullFolder) == was);
    }
    std::filesystem::remove_all(dir);
  }
}

// carriedAsOracle on a board of the tests.
void carriedAsOracleOf(const GridBoard& g, int grid, const std::vector<unsigned int>& depths,
                       unsigned int wallExtra, const std::filesystem::path& dir, CarriedTally& t,
                       unsigned int window = 3) {
  carriedAsOracle(g.puz, g.pr(), *g.start, grid, depths, wallExtra, dir, t, window);
}

}  // namespace

// The switch (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 3): a paused search
// that keeps every level and tells every stop apart, carried on in
// Efficiency mode, becomes the Efficiency mode search itself: the relaxed
// puzzle's, in a folder of that search's name, with each end's newest
// levels written again relaxed, the window's and the wall, and a state
// (BTSLSV08) that tells where each end was carried on from. On boards with
// one and two empty cells, with copies, with and without a path, saved at
// their first moves (ends not as deep as their wall: every level they
// have), a move short of their fewest and, where there is no path, twice
// as deep as the wall, with the guard and without it, against the oracle's
// sets.
TEST_CASE("sliding: a saved search that keeps every level is carried on as the relaxed puzzle's",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried");
  const std::filesystem::path dir = scratch.path() / "work";
  CarriedTally t;
  {
    INFO("walked cell board 4 (one empty cell)");
    carriedAsOracleOf(walkedCellBoard(4, 8), 3, {3, 0}, 1, dir, t);
  }
  {
    INFO("walked cell board 125 (two empty cells)");
    carriedAsOracleOf(walkedCellBoard(125, 8), 3, {1, 0}, 1, dir, t);
  }
  {
    INFO("cell board 14 (no path, two empty cells)");
    const GridBoard g = cellBoard(14, true);
    carriedAsOracleOf(g, 3, {24}, 1, dir, t);
    // no guard
    carriedAsOracleOf(g, 3, {22}, 0, dir, t);
  }
  {
    INFO("mini heart 3 with copies");
    carriedAsOracleOf(miniHeartBoard(3, 4, true), 6, {0}, 1, dir, t);
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    carriedAsOracle(heart, heart.getProblem(0), start, 6, {0}, 1, dir, t);
  }
  WARN("carried on as the relaxed puzzle's: " << t.switches << " switches, " << t.levels
                                             << " levels written again, " << t.wall
                                             << " of them of a wall, " << t.shallow
                                             << " ends not as deep as their wall, " << t.deep
                                             << " deeper");
  CHECK(t.switches == 8);
  CHECK(t.wall >= 12);
  CHECK(t.deep >= 4);
  CHECK(t.shallow >= 4);
}

// The same on more boards and depths: every depth of a board's first
// moves, boards with copies and with the relaxed puzzle a move short of the
// board's, levels of thousands of arrangements, three levels past the
// wall's own.
TEST_CASE("sliding: more saved searches that keep every level are carried on as the relaxed "
          "puzzle's",
          "[sliding][cells][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidecarried_more");
  const std::filesystem::path dir = scratch.path() / "work";
  CarriedTally t;
  {
    INFO("walked cell board 4 (one empty cell)");
    carriedAsOracleOf(walkedCellBoard(4, 8), 3, {1, 2, 5, 8}, 1, dir, t);
  }
  {
    INFO("walked cell board 125 (two empty cells)");
    carriedAsOracleOf(walkedCellBoard(125, 8), 3, {2}, 1, dir, t);
  }
  {
    INFO("the deep cell board (one empty cell)");
    carriedAsOracleOf(deepCellBoard(10), 3, {6, 0}, 1, dir, t);
  }
  {
    INFO("cell board 14 (no path, two empty cells)");
    const GridBoard g = cellBoard(14, true);
    carriedAsOracleOf(g, 3, {12, 20}, 1, dir, t);
    // no guard, and three levels past the wall's own
    carriedAsOracleOf(g, 3, {5}, 0, dir, t);
    carriedAsOracleOf(g, 3, {22}, 3, dir, t);
    // a wider window (asked for with the mode): one level of the wall left
    // below it, and none (the cuts are told all the same)
    carriedAsOracleOf(g, 3, {22}, 1, dir, t, 5);
    carriedAsOracleOf(g, 3, {22}, 1, dir, t, 6);
  }
  {
    INFO("mini heart 3 with copies");
    carriedAsOracleOf(miniHeartBoard(3, 4, true), 6, {3}, 1, dir, t);
  }
  {
    INFO("mini heart 20 (the relaxed puzzle a move short)");
    carriedAsOracleOf(miniHeartBoard(20, 4), 6, {10, 0}, 1, dir, t);
  }
  {
    INFO("two-stop unit");
    carriedAsOracleOf(twoStopUnitBoard(true), 3, {2, 0}, 1, dir, t);
  }
  {
    INFO("wide heart with copies");
    carriedAsOracleOf(wideHeartBoard(true, 3), 6, {14}, 1, dir, t);
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    carriedAsOracle(heart, heart.getProblem(0), start, 6, {1}, 1, dir, t);
  }
  WARN("carried on as the relaxed puzzle's: " << t.switches << " switches, " << t.levels
                                             << " levels written again, " << t.wall
                                             << " of them of a wall, " << t.shallow
                                             << " ends not as deep as their wall, " << t.deep
                                             << " deeper");
  CHECK(t.switches == 20);
  CHECK(t.wall >= 30);
  CHECK(t.deep >= 8);
  CHECK(t.shallow >= 8);
}

// The switch ends short at each of its points and leaves nothing but the
// saved search, which is only ever read (stage 3): no room for the levels
// written again (refused with what it lacks, nothing written); a pause and
// an abort before each level's rewrite; a disk that fails at each of many
// points of the writing (failWriteAt, counted over all the levels); a
// folder left half made by a run that was killed. After each, the saved
// search is as it was (names, bytes, modification times), no folder of the
// carried-on search is there, none half made, and the switch made again
// gives the same folder as one never disturbed. A stop once every level is
// written finds the search made: a pause keeps it, an abort throws it away
// (it is this search's own) and leaves the saved one. And the whole switch
// on a saved search whose folder and files cannot be written to.
TEST_CASE("sliding: a search carried on as the relaxed puzzle's is stopped or refused and made again",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_stops");
  const std::filesystem::path dir = scratch.path() / "work";
  // a board with no path and two empty cells, saved 24 moves deep: small
  // levels, and both ends twice as deep as their wall of six
  const GridBoard g = cellBoard(14, true);
  const unsigned int depth = 24;
  SlideSearch full = nestedSearch(3);
  full.workDir = dir.string();
  full.maxDepth = depth;
  full.threads = 2;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
  REQUIRE(full.outcome == SlideOutcome::Stopped);
  REQUIRE(full.saved);
  const std::filesystem::path fullFolder = dir / searchName(g.puz, g.pr(), *g.start, full).folder;
  const std::filesystem::path carried =
      dir / searchName(g.puz, g.pr(), *g.start, efficiencySearch(3, dir, false)).folder;
  std::filesystem::path making = carried;
  making += ".making";
  const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
  const std::string written = " is written again in the relaxed puzzle's keys: ";
  // only the saved search, as it was
  const auto untouched = [&] {
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
    CHECK(snapshot(fullFolder) == was);
  };
  const auto switched = [&] {
    SlideSearch s = efficiencySearch(3, dir, true);
    s.maxDepth = depth;
    return s;
  };

  // the switch never disturbed: what every other must come to
  {
    SlideSearch made = switched();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    REQUIRE(made.convertedFrom == fullFolder.string());
  }
  const RelaxedFolder whole = relaxedFolder(carried);
  const std::size_t levels = whole.levels.size();
  // (each end its window's three levels and its wall's three)
  REQUIRE(levels == 12);
  CHECK(snapshot(fullFolder) == was);
  std::filesystem::remove_all(carried);
  // made again: the same folder, and gone again
  const auto again = [&] {
    SlideSearch made = switched();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == fullFolder.string());
    CHECK_FALSE(std::filesystem::exists(making));
    CHECK(relaxedFolder(carried) == whole);
    CHECK(snapshot(fullFolder) == was);
    std::filesystem::remove_all(carried);
  };

  // no room: refused with what it lacks, and nothing written
  {
    // the levels taken, as the saved search has them: their bytes, and
    // twice the largest
    std::uint64_t bytes = 0;
    std::uint64_t largest = 0;
    for (const auto& [name, keys] : whole.levels) {
      const std::uint64_t size = std::filesystem::file_size(fullFolder / name);
      bytes += size;
      largest = std::max(largest, size);
    }
    const std::uint64_t need = bytes + 2 * largest;
    SlideSearch tight = switched();
    tight.diskBudget = 1;
    SlideLog log;
    log.watch(tight);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, tight).has_value());
    CHECK(tight.outcome == SlideOutcome::Disk);
    CHECK(tight.fromSavedRefused);
    CHECK(tight.savedUnread);
    CHECK_FALSE(tight.resumed);
    CHECK(tight.convertedFrom.empty());
    INFO(tight.error);
    CHECK(tight.error.find("its newest levels, " + sliding::bytesText(bytes) +
                           ", have to be written again in the relaxed puzzle's keys, which takes "
                           "up to " +
                           sliding::bytesText(need) + " on the disk, " +
                           sliding::bytesText(need - 1) +
                           " more than the 0.0 MB the search may use in " + dir.string()) !=
          std::string::npos);
    CHECK_FALSE(log.says(written));
    untouched();
  }

  // a stop before each level is written again, a pause as an abort
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    for (std::size_t before = 0; before < levels; before++) {
      // (an abort: before the first, the second and the last)
      if (kind == StopKind::Abort && before != 0 && before != 1 && before + 1 != levels) {
        continue;
      }
      INFO((kind == StopKind::Pause ? "a pause" : "an abort") << " once " << before
                                                              << " levels are written");
      const StopSource stop;
      SlideSearch made = switched();
      made.stop = stop.token();
      std::atomic<std::int64_t> pickingUp{0};
      made.pickingUpSince = &pickingUp;
      std::size_t told = 0;
      bool searching = false;
      bool stoppedSaid = false;
      made.onLog = [&](LogLevel, const std::string& line) {
        if (line.find(written) != std::string::npos && ++told == before) {
          CHECK(pickingUp.load() != 0);
          stop.request(kind);
        }
        stoppedSaid = stoppedSaid ||
                      (line.starts_with(kind == StopKind::Pause
                                            ? "The search stopped while the levels"
                                            : "The search was aborted while the levels") &&
                       line.ends_with("nothing of that is kept, and the saved search is left as "
                                      "it was."));
      };
      made.onDepth = [&](std::uint64_t) { searching = true; };
      if (before == 0) {
        stop.request(kind);
      }
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
      CHECK(made.outcome == SlideOutcome::Stopped);
      CHECK(made.saved == (kind == StopKind::Pause));
      CHECK_FALSE(made.resumed);
      CHECK_FALSE(made.fromSavedRefused);
      CHECK_FALSE(made.savedUnread);
      CHECK(made.convertedFrom.empty());
      CHECK_FALSE(searching);
      CHECK(told == before);
      CHECK(stoppedSaid);
      CHECK(pickingUp.load() == 0);
      untouched();
    }
  }
  again();

  // a stop once the last level is written: the search is made. A pause
  // keeps it, the folder whole; an abort throws it away, and the saved
  // search stays
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    INFO((kind == StopKind::Pause ? "a pause" : "an abort") << " once every level is written");
    const StopSource stop;
    SlideSearch made = efficiencySearch(3, dir, true);
    made.stop = stop.token();
    std::size_t told = 0;
    made.onLog = [&](LogLevel, const std::string& line) {
      if (line.find(written) != std::string::npos && ++told == levels) {
        stop.request(kind);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == fullFolder.string());
    CHECK(made.resumed);
    CHECK(made.saved == (kind == StopKind::Pause));
    CHECK_FALSE(std::filesystem::exists(making));
    if (kind == StopKind::Pause) {
      CHECK(relaxedFolder(carried) == whole);
      CHECK(snapshot(fullFolder) == was);
      std::filesystem::remove_all(carried);
    }
    untouched();
  }

  // a disk that fails: at the first byte, and at marks further and further
  // into what the switch writes, until it is through
  {
    int failures = 0;
    bool through = false;
    for (std::uint64_t mark = 1; !through && mark < (std::uint64_t{1} << 40);
         mark += mark / 2 + 1) {
      INFO("the disk fails after " << mark << " bytes");
      SlideSearch made = switched();
      made.failWriteAt = mark;
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
      if (made.outcome == SlideOutcome::Stopped) {
        // written whole below the mark
        through = true;
        CHECK(made.convertedFrom == fullFolder.string());
        CHECK(relaxedFolder(carried) == whole);
        CHECK(snapshot(fullFolder) == was);
        std::filesystem::remove_all(carried);
        break;
      }
      failures++;
      CHECK(made.outcome == SlideOutcome::Disk);
      CHECK(made.fromSavedRefused);
      CHECK(made.savedUnread);
      CHECK_FALSE(made.resumed);
      CHECK(made.convertedFrom.empty());
      INFO(made.error);
      CHECK(made.error.starts_with("The saved search could not be carried on with a window of "
                                   "levels: "));
      CHECK(made.error.find(" could not be written again in " + carried.string() + ": ") !=
            std::string::npos);
      CHECK(made.error.ends_with(". It is kept as it is."));
      untouched();
    }
    CHECK(through);
    WARN("the switch refused for a failing disk at " << failures << " marks");
    CHECK(failures >= 8);
  }
  again();

  // a folder left half made by a run that was killed goes first
  {
    std::filesystem::create_directories(making / "000001.keys.runs");
    std::ofstream(making / "000001.keys.runs" / "000000.keys") << "left";
    std::ofstream(making / "000001.keys") << "left";
    std::ofstream(making / "state.bin") << "BTSLSV08";
    again();
  }

  // The saved search's folder and files cannot be written to, renamed or
  // deleted (their permissions): the switch reads them and is made all the
  // same.
  {
    using std::filesystem::perms;
    for (const auto& e : std::filesystem::directory_iterator(fullFolder)) {
      std::filesystem::permissions(e.path(), perms::owner_read | perms::group_read);
    }
    std::filesystem::permissions(fullFolder,
                                 perms::owner_read | perms::owner_exec | perms::group_read |
                                     perms::group_exec);
    // (a run with every right, root's, would write there all the same: the
    // snapshot below still tells)
    const bool held = !std::ofstream(fullFolder / "probe").is_open();
    again();
    std::filesystem::permissions(fullFolder, perms::owner_all);
    for (const auto& e : std::filesystem::directory_iterator(fullFolder)) {
      std::filesystem::permissions(e.path(), perms::owner_read | perms::owner_write);
    }
    if (!held) {
      std::filesystem::remove(fullFolder / "probe");
      WARN("the saved search's folder could be written to with its permissions taken away");
    }
    CHECK(snapshot(fullFolder) == was);
  }

  // A state that names a level by a path into the saved search's own folder
  // (a damaged one): the file written again under that name would be the
  // saved search's own. Refused before anything is written.
  {
    const std::string good = bytesOf(fullFolder / "state.bin");
    sliding::detail::SavedSearch f;
    REQUIRE(sliding::detail::readState(fullFolder, f, true));
    const std::string level = f.side[0].cur;
    f.side[0].cur = "../" + fullFolder.filename().string() + "/" + level;
    REQUIRE(sliding::detail::writeState(fullFolder, f));
    const std::map<std::string, FileSnapshot> damaged = snapshot(fullFolder);
    SlideSearch made = switched();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Disk);
    CHECK(made.fromSavedRefused);
    CHECK(made.savedUnread);
    INFO(made.error);
    CHECK(made.error.find(" names a level, " + f.side[0].cur +
                          ", that is no file of its own folder") != std::string::npos);
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
    CHECK(snapshot(fullFolder) == damaged);
    CHECK(damaged.at(level) == was.at(level));
    // (the state as it was, for what follows)
    std::ofstream(fullFolder / "state.bin", std::ios::binary | std::ios::trunc) << good;
    CHECK(bytesOf(fullFolder / "state.bin") == good);
  }

  // The saved search with levels in an offload folder (decision 0050): the
  // wall reaches back to levels such a search has moved there, which are
  // read where they are. (Moved here by hand, the state naming them there
  // as the search does, so that which levels are there does not hang on the
  // mover's pace.) The carried-on search's levels are all its own folder's,
  // the same as ever, and nothing of the saved search changes in either
  // place.
  {
    const std::filesystem::path away =
        std::filesystem::absolute(scratch.path() / "nas" / fullFolder.filename());
    std::filesystem::create_directories(away);
    sliding::detail::SavedSearch f;
    REQUIRE(sliding::detail::readState(fullFolder, f, true));
    f.offloadDirs = {away.string()};
    int moved = 0;
    for (sliding::detail::SavedSide& side : f.side) {
      side.storedAt.assign(side.stored.size(), 0);
      for (std::size_t k = 0; k < side.stored.size(); k++) {
        // every level older than the window's, the wall's among them
        if (side.stored[k].first + 3 <= side.depth) {
          std::filesystem::rename(fullFolder / side.stored[k].second,
                                  away / side.stored[k].second);
          side.storedAt[k] = 1;
          moved++;
        }
      }
    }
    REQUIRE(moved >= 12);
    REQUIRE(sliding::detail::writeState(fullFolder, f));
    REQUIRE(stateMagic(fullFolder) == "BTSLSV05");
    const std::map<std::string, FileSnapshot> wasHere = snapshot(fullFolder);
    const std::map<std::string, FileSnapshot> wasThere = snapshot(away);
    SlideSearch made = switched();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == fullFolder.string());
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    CHECK(st.offloadDirs.empty());
    for (const sliding::detail::SavedSide& side : st.side) {
      CHECK(side.wall.size() == 3);
      for (const auto& [level, name] : side.wall) {
        // taken from the offload folder, a file of the search's own folder
        CHECK(wasThere.contains(name));
        CHECK(std::filesystem::is_regular_file(carried / name));
      }
    }
    CHECK(relaxedFolder(carried) == whole);
    CHECK(snapshot(fullFolder) == wasHere);
    CHECK(snapshot(away) == wasThere);
    CHECK(foldersIn(scratch.path() / "nas") ==
          std::set<std::string>{fullFolder.filename().string()});
  }
  std::filesystem::remove_all(dir);
}

// What was a switch before this one is one still (stage 3): a saved search
// that keeps every level carried on with a window of its own keys (its
// levels linked) and with ranked keys (written again), asked for without
// the relaxed puzzle, makes the folder and the state it made, byte for
// byte in state.bin (BTSLSV03, worked out here from the saved search's
// state). And Efficiency mode's switch on a board with ranked keys and no
// relaxed puzzle is the ranked one, under the Efficiency mode search's own
// name there, carried on to the board's fewest moves; the log says why it
// is not the relaxed puzzle's.
TEST_CASE("sliding: the switches to a window of the board's own keys are what they were",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_before");
  const std::filesystem::path dir = scratch.path() / "work";
  {
    const GridBoard g = deepCellBoard(10);
    for (const bool ranked : {false, true}) {
      for (const unsigned int window : {3U, 4U}) {
        for (const unsigned int depth : {2U, 7U}) {
          INFO((ranked ? "ranked keys" : "the saved search's keys")
               << ", a window of " << window << ", saved " << depth << " moves deep");
          SlideSearch full = nestedSearch(3);
          full.workDir = dir.string();
          full.maxDepth = depth;
          full.threads = 2;
          CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
          REQUIRE(full.saved);
          const std::filesystem::path fullFolder =
              dir / searchName(g.puz, g.pr(), *g.start, full).folder;
          const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
          SlideSearch made = nestedSearch(3);
          made.workDir = dir.string();
          made.window = window;
          made.ranked = ranked;
          made.windowFromSaved = true;
          // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
          made.keepSaved = true;
          made.maxDepth = depth;
          made.threads = 3;
          SlideLog log;
          log.watch(made);
          const std::filesystem::path folder =
              dir / searchName(g.puz, g.pr(), *g.start, made).folder;
          CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
          REQUIRE(made.outcome == SlideOutcome::Stopped);
          CHECK(made.convertedFrom == fullFolder.string());
          CHECK(made.rankedKeys == ranked);
          CHECK_FALSE(made.relaxedSearch);
          CHECK(log.says(ranked ? ", written again in ranked keys in "
                                : ", linked to its files (no disk taken)"));
          CHECK_FALSE(log.says("relaxed puzzle"));
          const sliding::detail::SavedSearch expected =
              windowStateFrom(fullFolder, folder, window, 0);
          CHECK(bytesOf(folder / "state.bin") == windowStateBytes(expected, false));
          std::size_t named = 0;
          for (const sliding::detail::SavedSide& side : expected.side) {
            CHECK(side.wall.empty());
            named += (side.prev.empty() ? 0U : 1U) + 1U + side.stored.size();
          }
          CHECK(filesIn(folder) == named + 1);
          CHECK(snapshot(fullFolder) == was);
          std::filesystem::remove_all(dir);
        }
      }
    }
  }

  // ranked keys and no relaxed puzzle: Efficiency mode's switch is the
  // ranked one
  bool boardMade = false;
  const GridBoard g = pocketBoard(1132, boardMade);
  REQUIRE(boardMade);
  SlideSearch straight = nestedSearch(3);
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
  REQUIRE(whole.has_value());
  const unsigned int moves = whole->getMoves();
  REQUIRE(moves >= 6);
  const SlideSearchName name = searchName(g.puz, g.pr(), *g.start, efficiencySearch(3, dir, false));
  REQUIRE(name.rankedKeys);
  REQUIRE_FALSE(name.relaxed);
  const std::filesystem::path folder = dir / name.folder;
  for (const unsigned int depth : {2U, 4U}) {
    INFO("saved " << depth << " moves deep");
    SlideSearch full = nestedSearch(3);
    full.workDir = dir.string();
    full.maxDepth = depth;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
    REQUIRE(full.outcome == SlideOutcome::Stopped);
    REQUIRE(full.saved);
    const std::filesystem::path fullFolder = dir / searchName(g.puz, g.pr(), *g.start, full).folder;
    REQUIRE(stateMagic(fullFolder) == "BTSLSV02");
    const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
    SlideSearch made = efficiencySearch(3, dir, true);
    made.maxDepth = depth;
    SlideLog log;
    log.watch(made);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == fullFolder.string());
    CHECK(made.rankedKeys);
    CHECK_FALSE(made.relaxedSearch);
    CHECK_FALSE(made.unrelaxedWhy.empty());
    CHECK(log.says(", written again in ranked keys in "));
    CHECK(log.says("The search is not the relaxed puzzle's: " + made.unrelaxedWhy + "."));
    CHECK_FALSE(log.says("carried on as the relaxed puzzle's"));
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string(), name.folder});
    CHECK(bytesOf(folder / "state.bin") ==
          windowStateBytes(windowStateFrom(fullFolder, folder, 3, 0), false));
    // carried on as any Efficiency mode search, to the board's fewest moves
    SlideSearch rest = efficiencySearch(3, dir, false);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
    REQUIRE(path.has_value());
    CHECK(rest.resumed);
    CHECK(rest.convertedFrom.empty());
    CHECK_FALSE(rest.relaxedSearch);
    CHECK(path->getMoves() == moves);
    checkGridPath(g, *path);
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
    CHECK(snapshot(fullFolder) == was);
    std::filesystem::remove_all(dir);
  }
}

namespace {

// Every file and folder under `dir`, with its size and modification time
// (folders' too): a look that writes nothing leaves it as it was.
std::map<std::string, std::pair<std::uintmax_t, std::filesystem::file_time_type>> treeOf(
    const std::filesystem::path& dir) {
  std::map<std::string, std::pair<std::uintmax_t, std::filesystem::file_time_type>> out;
  out[""] = {0, std::filesystem::last_write_time(dir)};
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    out[std::filesystem::relative(e.path(), dir).string()] = {
        e.is_regular_file() ? e.file_size() : 0, e.last_write_time()};
  }
  return out;
}

// The levels a switch wrote again, as its log tells them in turn (windowWrittenAgain's
// lines): the end (0 the start's) and the level.
std::vector<std::pair<int, unsigned int>> levelsWritten(SlideLog& log) {
  std::vector<std::pair<int, unsigned int>> out;
  const std::lock_guard<std::mutex> lock(log.m);
  for (const std::string& line : log.lines) {
    if (line.starts_with("Level ") && line.find(" of the saved search (") != std::string::npos) {
      const auto level = static_cast<unsigned int>(std::stoul(line.substr(6)));
      out.emplace_back(line.find(" of the goal end ") != std::string::npos ? 1 : 0, level);
    }
  }
  return out;
}

}  // namespace

// What a switch would make of a paused search that keeps every level, told
// before it (slideCarryPlan; sliding.resumeAdvice's carryOn and carry, the
// CLI's --slide-carry-check, docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md stage 6) by
// the switch's own plan and room check, nothing written: the relaxed
// puzzle's search on a board that has it, with the levels it then writes
// again in the order it writes them and the folder it makes; ranked keys on
// a board that has them and no relaxed puzzle; links for a window of the
// board's own keys. A refusal for room is told in the words the switch then
// gives, and so is a level missing. Nothing where nothing is saved, and
// once the search with the window is (it is carried on as it is). The work
// folder, every file and folder of it, as it was after each look.
TEST_CASE("sliding: what a switch would make of a saved search is told before it with nothing written",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_plan");
  const std::filesystem::path dir = scratch.path() / "work";
  const auto plan = [&](const GridBoard& g, const SlideSearch& search) {
    const auto before = treeOf(dir);
    SlideCarryPlan out = slideCarryPlan(g.puz, g.pr(), *g.start, search);
    CHECK(treeOf(dir) == before);
    return out;
  };
  const auto saveFull = [&](const GridBoard& g, unsigned int depth) {
    SlideSearch full = nestedSearch(3);
    full.workDir = dir.string();
    full.maxDepth = depth;
    full.threads = 2;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
    REQUIRE(full.saved);
    return dir / searchName(g.puz, g.pr(), *g.start, full).folder;
  };
  const auto sums = [](const SlideCarryPlan& p) {
    std::uint64_t bytes = 0;
    std::uint64_t largest = 0;
    for (const SlideCarryLevel& level : p.levels) {
      bytes += level.bytes;
      largest = std::max(largest, level.bytes);
    }
    CHECK(p.bytes == bytes);
    return largest;
  };
  {
    INFO("the relaxed puzzle's search");
    const GridBoard g = deepCellBoard(10);
    std::filesystem::create_directories(dir);
    CHECK(plan(g, efficiencySearch(3, dir, true)).carryOn == SlideCarryOn::None);
    const std::filesystem::path fullFolder = saveFull(g, 7);
    const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
    // (without windowFromSaved nothing is made of it)
    CHECK(plan(g, efficiencySearch(3, dir, false)).carryOn == SlideCarryOn::None);
    const SlideCarryPlan p = plan(g, efficiencySearch(3, dir, true));
    INFO(p.why);
    REQUIRE(p.carryOn == SlideCarryOn::Relaxed);
    CHECK(p.from == fullFolder.string());
    CHECK(p.into == (dir / searchName(g.puz, g.pr(), *g.start, efficiencySearch(3, dir, false))
                               .folder)
                        .string());
    CHECK(p.depth[0] + p.depth[1] == 7);
    const std::uint64_t largest = sums(p);
    CHECK(std::ranges::any_of(p.levels, &SlideCarryLevel::wall));
    CHECK(p.room == p.bytes + 2 * largest);
    CHECK(p.roomFree > p.room);
    CHECK(p.roomWhy.empty());
    CHECK(p.why.empty());
    // no room: told in the switch's words, and the switch refuses so
    SlideSearch tight = efficiencySearch(3, dir, true);
    tight.diskBudget = 1;
    const SlideCarryPlan none = plan(g, tight);
    CHECK(none.carryOn == SlideCarryOn::Relaxed);
    CHECK(none.roomFree < none.room);
    CHECK(none.roomWhy.starts_with("its newest levels, "));
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, tight).has_value());
    CHECK(tight.fromSavedRefused);
    CHECK(tight.error == "The saved search could not be carried on with a window of levels: " +
                             none.roomWhy + ". It is kept as it is.");
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
    // The level search's own budget (decision 0050, audit B): a share of the
    // disk (diskPercent) half the room it needs refuses it, and so it does
    // with a budget in bytes that has room beside it, the smaller counting;
    // so does the free space asked to be left (diskMinFree). Each says which.
    {
      std::error_code ec;
      const std::uintmax_t capacity = std::filesystem::space(dir, ec).capacity;
      REQUIRE_FALSE(ec);
      const auto refused = [&](SlideSearch s, const std::string& limit) {
        const SlideCarryPlan q = plan(g, s);
        INFO(q.roomWhy);
        CHECK(q.carryOn == SlideCarryOn::Relaxed);
        CHECK(q.room == p.room);
        CHECK(q.roomFree < q.room);
        CHECK(q.roomWhy.ends_with(" the search may use in " + dir.string() + " (" + limit + ")"));
        CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
        CHECK(s.fromSavedRefused);
        CHECK(s.error == "The saved search could not be carried on with a window of levels: " +
                             q.roomWhy + ". It is kept as it is.");
        CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
        return q;
      };
      SlideSearch share = efficiencySearch(3, dir, true);
      share.diskPercent = 50.0 * static_cast<double>(p.room) / static_cast<double>(capacity);
      char percent[32];
      std::snprintf(percent, sizeof(percent), "%g%%", share.diskPercent);
      const std::string byShare =
          std::string(percent) + " of the " + sliding::bytesText(capacity) + " disk, as asked";
      const SlideCarryPlan small = refused(share, byShare);
      CHECK(small.roomFree <= p.room / 2 + 1);
      share.diskBudget = p.roomFree;
      CHECK(refused(share, byShare).roomFree == small.roomFree);
      SlideSearch keepFree = efficiencySearch(3, dir, true);
      // (a terabyte past the free space: none of it left, however that moves)
      keepFree.diskMinFree = std::filesystem::space(dir, ec).available + 1000000000000ULL;
      (void)refused(keepFree, "what leaves the " + sliding::bytesText(keepFree.diskMinFree) +
                                  " asked to be kept free there");
    }
    // What a switch that was cut short left behind (the program killed: a
    // folder `<into>.making` with a level and its runs) counts as room: the
    // switch removes it before it asks for room, so the advice, which looks
    // while it is still there, credits its bytes (audit C's finding: the
    // question said "no room" where the switch would go through). The free
    // space to leave is set so that the room lacks half the leftover's
    // bytes without it and has half of them to spare with it, far more
    // either way than the disk's free space moves meanwhile.
    {
      const std::filesystem::path making = std::filesystem::path(p.into + ".making");
      const std::uint64_t left = 8000000000ULL;
      const auto held = [&]() {
        SlideSearch s = efficiencySearch(3, dir, true);
        const std::optional<std::uint64_t> free = availableDiskBytes(dir);
        REQUIRE(free.has_value());
        REQUIRE(*free > left);
        s.diskMinFree = *free + left / 2 - p.room;
        return s;
      };
      // nothing left behind: no room
      const SlideCarryPlan without = plan(g, held());
      CHECK(without.carryOn == SlideCarryOn::Relaxed);
      CHECK(without.roomFree < without.room);
      CHECK_FALSE(without.roomWhy.empty());
      // a level and a run of it left behind (their sizes are what counts:
      // the files here take no disk)
      std::filesystem::create_directories(making / "f-7.keys.runs");
      { const std::ofstream level(making / "f-7.keys"); }
      { const std::ofstream run(making / "f-7.keys.runs" / "run-1"); }
      std::filesystem::resize_file(making / "f-7.keys", left / 4);
      std::filesystem::resize_file(making / "f-7.keys.runs" / "run-1", left - left / 4);
      CHECK(sliding::detail::leftoverMakingBytes(p.into) == left);
      const SlideCarryPlan with = plan(g, held());
      INFO(with.roomWhy);
      CHECK(with.carryOn == SlideCarryOn::Relaxed);
      CHECK(with.room == p.room);
      CHECK(with.roomFree >= with.room);
      CHECK(with.roomWhy.empty());
      // a file with another name too frees nothing when it goes (a linked
      // switch cut short), and is not counted
      std::filesystem::create_hard_link(making / "f-7.keys", dir / "elsewhere.keys");
      CHECK(sliding::detail::leftoverMakingBytes(p.into) == left - left / 4);
      std::filesystem::remove(dir / "elsewhere.keys");
      // nor is what a link under that name points at (the switch removes
      // the link alone)
      std::filesystem::rename(making, dir / "kept-apart");
      std::filesystem::create_directory_symlink(dir / "kept-apart", making);
      CHECK(sliding::detail::leftoverMakingBytes(p.into) == 0);
      std::filesystem::remove(making);
      std::filesystem::rename(dir / "kept-apart", making);
      // the switch takes it away first and goes through (with the disk it
      // has here: these files freed none)
      SlideSearch through = efficiencySearch(3, dir, true);
      through.maxDepth = 7;
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, through).has_value());
      REQUIRE(through.outcome == SlideOutcome::Stopped);
      CHECK(through.convertedFrom == p.from);
      CHECK_FALSE(std::filesystem::exists(making));
      CHECK(sliding::detail::leftoverMakingBytes(p.into) == 0);
      // (made again below, from nothing)
      std::filesystem::remove_all(p.into);
      CHECK(snapshot(fullFolder) == was);
    }
    // the switch: the plan's levels in the plan's order, the plan's folder
    SlideSearch made = efficiencySearch(3, dir, true);
    made.maxDepth = 7;
    SlideCarryProgress told;
    made.carry = &told;
    SlideLog log;
    log.watch(made);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == p.from);
    CHECK(std::filesystem::is_directory(p.into));
    CHECK(filesIn(p.into) == p.levels.size() + 1);
    std::vector<std::pair<int, unsigned int>> planned;
    for (const SlideCarryLevel& level : p.levels) {
      planned.emplace_back(level.side, level.level);
    }
    CHECK(levelsWritten(log) == planned);
    // (the progress: no level written any more, and the cuts)
    CHECK(told.levels.load() == 0);
    CHECK(told.from[0].load() == p.depth[0]);
    CHECK(told.from[1].load() == p.depth[1]);
    CHECK(snapshot(fullFolder) == was);
    // once made, it is carried on as it is: nothing more is made (what it
    // was made from told beside it, for the session's Abort)
    const SlideCarryPlan after = plan(g, efficiencySearch(3, dir, true));
    CHECK(after.carryOn == SlideCarryOn::None);
    CHECK(after.madeFrom == p.from);
    CHECK(after.madeInto == p.into);
    CHECK(after.why.empty());
    std::filesystem::remove_all(dir);
  }
  {
    INFO("a window of the board's own keys: links");
    const GridBoard g = deepCellBoard(10);
    std::filesystem::create_directories(dir);
    const std::filesystem::path fullFolder = saveFull(g, 7);
    SlideSearch linked = nestedSearch(3);
    linked.workDir = dir.string();
    linked.window = 3;
    linked.windowFromSaved = true;
    // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
    linked.keepSaved = true;
    const SlideCarryPlan p = plan(g, linked);
    INFO(p.why);
    REQUIRE(p.carryOn == SlideCarryOn::Linked);
    CHECK(p.from == fullFolder.string());
    (void)sums(p);
    CHECK(p.levels.size() == 6);
    CHECK_FALSE(std::ranges::any_of(p.levels, &SlideCarryLevel::wall));
    CHECK(p.room == 0);
    CHECK(p.roomFree == 0);
    linked.maxDepth = 7;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, linked).has_value());
    CHECK(linked.convertedFrom == p.from);
    CHECK(filesIn(p.into) == p.levels.size() + 1);
    std::filesystem::remove_all(dir);
  }
  {
    INFO("ranked keys, the board having no relaxed puzzle");
    bool boardMade = false;
    const GridBoard g = pocketBoard(1132, boardMade);
    REQUIRE(boardMade);
    std::filesystem::create_directories(dir);
    const std::filesystem::path fullFolder = saveFull(g, 4);
    const SlideCarryPlan p = plan(g, efficiencySearch(3, dir, true));
    INFO(p.why);
    REQUIRE(p.carryOn == SlideCarryOn::Ranked);
    CHECK(p.from == fullFolder.string());
    const std::uint64_t largest = sums(p);
    CHECK_FALSE(std::ranges::any_of(p.levels, &SlideCarryLevel::wall));
    CHECK(p.room == p.bytes + 2 * largest);
    SlideSearch made = efficiencySearch(3, dir, true);
    made.maxDepth = 4;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.convertedFrom == p.from);
    CHECK(made.rankedKeys);
    CHECK(filesIn(p.into) == p.levels.size() + 1);
    std::filesystem::remove_all(dir);
  }
  {
    INFO("a level the saved search names is missing");
    const GridBoard g = deepCellBoard(10);
    std::filesystem::create_directories(dir);
    const std::filesystem::path fullFolder = saveFull(g, 7);
    const SlideCarryPlan whole = plan(g, efficiencySearch(3, dir, true));
    REQUIRE(whole.carryOn == SlideCarryOn::Relaxed);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(fullFolder, st, true));
    const std::filesystem::path gone = fullFolder / st.side[0].cur;
    REQUIRE(std::filesystem::remove(gone));
    const SlideCarryPlan p = plan(g, efficiencySearch(3, dir, true));
    CHECK(p.carryOn == SlideCarryOn::None);
    CHECK(p.why.find(gone.string() + ", a level the search names, is missing") !=
          std::string::npos);
    SlideSearch made = efficiencySearch(3, dir, true);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.fromSavedRefused);
    CHECK(made.error == p.why);
    std::filesystem::remove_all(dir);
  }
}

// The state of a carried-on search (BTSLSV08): what BTSLSV03 holds, then
// each end's cut and wall, then what the saved search had visited, then the
// offload folders as BTSLSV07 has them or a count of none, and last, while
// there is one, the saved search it was made from that is still to be
// deleted (SavedSearch::source). Its meeting (BTSLSV09): BTSLSV06, then each
// end's cut, that count and, last, that saved search. A state that ends
// before that names none: so every such state written before the search
// deleted its saved search by itself reads, and nothing is deleted for it.
// Written only for a search with a cut or with a saved search to delete (a
// window of the board's own keys too, then with no cut); a state that is
// not what the switch or the search writes is a damaged one; and every
// earlier state is written and read as it was, with no cut, no wall and no
// saved search to delete.
TEST_CASE("sliding: the state of a search carried on as the relaxed puzzle's",
          "[sliding][window][carry]") {
  const ScratchDir scratch("slidecarried_state");
  const std::filesystem::path dir = scratch.path() / "slide-0123456789abcdef";
  std::filesystem::create_directories(dir);
  using sliding::detail::readState;
  using sliding::detail::SavedSearch;
  using sliding::detail::writeState;
  const auto write = [&](const std::string& bytes) {
    std::ofstream(dir / "state.bin", std::ios::binary | std::ios::trunc) << bytes;
  };
  SavedSearch st;
  st.problemKey = 7;
  st.searchKey = 8;
  st.visited = 1000;
  st.oneWayRepeats = 3;
  st.fileNumber = 40;
  st.nested = true;
  st.bidirectional = true;
  st.window = 3;
  st.side[0] = {9, "000030.keys", "000032.keys", {{7, "000028.keys"}}, {}};
  st.side[1] = {8, "000031.keys", "000033.keys", {{6, "000027.keys"}}, {}};

  // no cut: BTSLSV03, as ever, and read with none
  REQUIRE(writeState(dir, st));
  CHECK(bytesOf(dir / "state.bin") == windowStateBytes(st, false));
  SavedSearch back;
  REQUIRE(readState(dir, back, true));
  CHECK(back.side[0].carriedFrom == 0);
  CHECK(back.side[1].wall.empty());

  // carried on: the cuts and the walls
  st.side[0].carriedFrom = 9;
  st.side[0].wall = {{5, "000024.keys"}, {6, "000026.keys"}};
  st.side[1].carriedFrom = 8;
  st.side[1].wall = {{4, "000023.keys"}, {5, "000025.keys"}};
  st.carriedVisited = 600;
  REQUIRE(writeState(dir, st));
  CHECK(stateMagic(dir) == "BTSLSV08");
  CHECK(bytesOf(dir / "state.bin") == windowStateBytes(st, true));
  REQUIRE(readState(dir, back, true));
  CHECK(back.window == 3);
  CHECK(back.visited == 1000);
  CHECK(back.carriedVisited == 600);
  CHECK(back.oneWayRepeats == 3);
  CHECK(back.fileNumber == 40);
  for (int i = 0; i < 2; i++) {
    CHECK(back.side[i].depth == st.side[i].depth);
    CHECK(back.side[i].prev == st.side[i].prev);
    CHECK(back.side[i].cur == st.side[i].cur);
    CHECK(back.side[i].stored == st.side[i].stored);
    CHECK(back.side[i].carriedFrom == st.side[i].carriedFrom);
    CHECK(back.side[i].wall == st.side[i].wall);
    CHECK(back.side[i].prevAt == 0);
    CHECK(back.side[i].storedAt.empty());
  }
  CHECK(back.offloadDirs.empty());
  const std::string text = sliding::detail::savedText(back);
  CHECK(text.find("carried on from 9 moves deep, wall 5=000024.keys 6=000026.keys") !=
        std::string::npos);
  CHECK(text.find("carried on from 8 moves deep, wall 4=000023.keys 5=000025.keys") !=
        std::string::npos);
  CHECK(text.find("1000 arrangements visited, 600 of them before it was carried on") !=
        std::string::npos);
  CHECK_FALSE(back.source.toFree);
  CHECK(text.find("still to be deleted") == std::string::npos);
  // the keys alone, as a saved search's owner is told
  SavedSearch keys;
  REQUIRE(readState(dir, keys, false));
  CHECK(keys.problemKey == 7);
  CHECK(keys.searchKey == 8);
  // The saved search it was made from, still to be deleted: its name, each
  // end's depth then (the cuts) and what it had visited, last. Without it
  // the state is byte for byte what it was before there was such a thing.
  const SavedSearch kept = st;
  const std::size_t sourceBytes = 1 + 2 * sizeof(std::uint64_t) + 2 * sizeof(std::uint32_t);
  st.source = {.toFree = true, .searchKey = 0x1122334455667788ULL, .depth = {9, 8}, .visited = 600};
  REQUIRE(writeState(dir, st));
  CHECK(stateMagic(dir) == "BTSLSV08");
  CHECK(bytesOf(dir / "state.bin") == windowStateBytes(st, true));
  CHECK(bytesOf(dir / "state.bin") ==
        windowStateBytes(kept, true) + windowStateBytes(st, true).substr(
                                           windowStateBytes(st, true).size() - sourceBytes));
  REQUIRE(readState(dir, back, true));
  CHECK(back.source == st.source);
  CHECK(back.side[0].wall == st.side[0].wall);
  CHECK(back.carriedVisited == 600);
  CHECK(sliding::detail::savedText(back).find(
            "made from the saved search slide-1122334455667788 (9 + 8 moves deep, 600 "
            "arrangements visited), which is still to be deleted") != std::string::npos);
  // A window of the board's own keys made from a saved search (ranked keys,
  // or its levels linked): no cut and no wall, written so only while it has
  // that saved search to delete, and as BTSLSV03 once it has not.
  {
    SavedSearch own = kept;
    for (sliding::detail::SavedSide& side : own.side) {
      side.carriedFrom = 0;
      side.wall.clear();
    }
    own.carriedVisited = 0;
    own.source = {.toFree = true, .searchKey = 77, .depth = {9, 6}, .visited = 400};
    REQUIRE(writeState(dir, own));
    CHECK(stateMagic(dir) == "BTSLSV08");
    CHECK(bytesOf(dir / "state.bin") == windowStateBytes(own, true));
    SavedSearch read;
    REQUIRE(readState(dir, read, true));
    CHECK(read.source == own.source);
    CHECK(read.side[0].carriedFrom == 0);
    CHECK(read.side[1].carriedFrom == 0);
    CHECK(read.side[0].wall.empty());
    CHECK(read.carriedVisited == 0);
    CHECK(read.side[0].stored == own.side[0].stored);
    // no deeper than the search, with no more visited
    for (const auto& bad : std::vector<sliding::detail::SavedSource>{
             {.toFree = true, .searchKey = 77, .depth = {10, 6}, .visited = 400},
             {.toFree = true, .searchKey = 77, .depth = {9, 9}, .visited = 400},
             {.toFree = true, .searchKey = 77, .depth = {9, 6}, .visited = 1001}}) {
      SavedSearch wrong = own;
      wrong.source = bad;
      write(windowStateBytes(wrong, true));
      CHECK_FALSE(readState(dir, read, true));
    }
    own.source = {};
    REQUIRE(writeState(dir, own));
    CHECK(stateMagic(dir) == "BTSLSV03");
    CHECK(bytesOf(dir / "state.bin") == windowStateBytes(own, false));
    REQUIRE(readState(dir, read, true));
    CHECK_FALSE(read.source.toFree);
  }
  // the wall used (the first level made at an end): the cut stays
  SavedSearch used = st;
  used.side[0].wall.clear();
  used.side[0].depth = 10;
  REQUIRE(writeState(dir, used));
  CHECK(stateMagic(dir) == "BTSLSV08");
  REQUIRE(readState(dir, back, true));
  CHECK(back.side[0].carriedFrom == 9);
  CHECK(back.side[0].depth == 10);
  CHECK(back.side[0].wall.empty());
  CHECK(back.side[1].wall == st.side[1].wall);
  // an end carried on from its first level has no cut; the other's tells
  SavedSearch one = st;
  one.side[0] = {0, "", "000032.keys", {}, {}};
  one.source.depth[0] = 0;
  REQUIRE(writeState(dir, one));
  CHECK(stateMagic(dir) == "BTSLSV08");
  REQUIRE(readState(dir, back, true));
  CHECK(back.side[0].carriedFrom == 0);
  CHECK(back.side[1].carriedFrom == 8);
  CHECK(back.source.depth[0] == 0);
  CHECK(back.source.depth[1] == 8);

  // with levels of the window in an offload folder (as BTSLSV07 names
  // them): the same signature, the folders after the walls
  const std::filesystem::path off =
      std::filesystem::absolute(scratch.path() / "nas" / "slide-0123456789abcdef");
  SavedSearch moved = st;
  moved.offloadDirs = {off.string()};
  moved.side[0].prevAt = 1;
  moved.side[0].storedAt = {1};
  moved.side[1].storedAt = {0};
  REQUIRE(writeState(dir, moved));
  CHECK(stateMagic(dir) == "BTSLSV08");
  REQUIRE(readState(dir, back, true));
  CHECK(back.offloadDirs == moved.offloadDirs);
  CHECK(back.side[0].prevAt == 1);
  CHECK(back.side[0].curAt == 0);
  CHECK(back.side[0].storedAt == std::vector<std::uint32_t>{1});
  CHECK(back.side[1].storedAt == std::vector<std::uint32_t>{0});
  CHECK(back.side[0].wall == st.side[0].wall);
  CHECK(back.side[1].carriedFrom == 8);
  CHECK(sliding::detail::levelPath(dir, back, 0, sliding::detail::SavedLevel::Prev) ==
        off / "000030.keys");
  CHECK(sliding::detail::storedPath(dir, back, 0, 0) == off / "000028.keys");
  CHECK(sliding::detail::storedPath(dir, back, 1, 0) == dir / "000027.keys");
  CHECK(sliding::detail::offloadFoldersOf(dir) == std::vector<std::filesystem::path>{off});
  // and such a state without the cuts is BTSLSV07, as it was
  SavedSearch plainMoved = moved;
  for (sliding::detail::SavedSide& side : plainMoved.side) {
    side.carriedFrom = 0;
    side.wall.clear();
  }
  // (and without a saved search to delete)
  plainMoved.source = {};
  REQUIRE(writeState(dir, plainMoved));
  CHECK(stateMagic(dir) == "BTSLSV07");
  REQUIRE(readState(dir, back, true));
  CHECK(back.side[0].carriedFrom == 0);
  CHECK(back.side[0].wall.empty());
  CHECK(back.offloadDirs == moved.offloadDirs);

  // damaged: not what is ever written
  const std::string good = windowStateBytes(st, true);
  write(good);
  REQUIRE(readState(dir, back, true));
  CHECK(back.source == st.source);
  {
    // cut short anywhere after the ends: but where the saved search still
    // to be deleted begins, which is the state without one (as every state
    // written before there was one), read with none
    const std::size_t ends = windowStateBytes(st, false).size();
    for (std::size_t n = ends; n < good.size(); n++) {
      write(good.substr(0, n));
      INFO("cut to " << n << " bytes of " << good.size());
      if (n == good.size() - sourceBytes) {
        REQUIRE(readState(dir, back, true));
        CHECK_FALSE(back.source.toFree);
        CHECK(back.side[0].wall == st.side[0].wall);
        CHECK(back.carriedVisited == 600);
      } else {
        CHECK_FALSE(readState(dir, back, true));
      }
    }
    // and nothing after it
    write(good + '\0');
    CHECK_FALSE(readState(dir, back, true));
  }
  const auto damaged = [&](const char* what, const std::function<void(SavedSearch&)>& change) {
    INFO(what);
    SavedSearch bad = st;
    change(bad);
    write(windowStateBytes(bad, true));
    CHECK_FALSE(readState(dir, back, true));
  };
  damaged("no cut at either end", [](SavedSearch& s) {
    s.side[0].carriedFrom = 0;
    s.side[1].carriedFrom = 0;
  });
  damaged("a cut deeper than the end", [](SavedSearch& s) { s.side[0].carriedFrom = 10; });
  damaged("a wall level at the end's depth", [](SavedSearch& s) { s.side[1].wall[1].first = 8; });
  damaged("wall levels not rising", [](SavedSearch& s) { s.side[0].wall[1].first = 5; });
  damaged("a wall level without a file", [](SavedSearch& s) { s.side[0].wall[0].second.clear(); });
  damaged("a window of one level", [](SavedSearch& s) { s.window = 1; });
  damaged("more visited before than in all", [](SavedSearch& s) { s.carriedVisited = 1001; });
  damaged("a saved search to delete that was not as deep as the cut",
          [](SavedSearch& s) { s.source.depth[0] = 8; });
  damaged("a saved search to delete with another count than before the switch",
          [](SavedSearch& s) { s.source.visited = 599; });
  {
    // the byte it begins with is 1
    for (const char first : {'\0', '\2'}) {
      std::string bad = good;
      bad[bad.size() - sourceBytes] = first;
      write(bad);
      CHECK_FALSE(readState(dir, back, true));
    }
  }
  {
    // a saved search with a window to delete (the later relaxed switch:
    // SavedSource::window): a byte of 3, its window after what it had
    // visited; a byte of 4 once its deletion is begun, the bytes after that
    const std::size_t at = good.size() - sourceBytes;
    SavedSearch win = st;
    win.source.window = 3;
    REQUIRE(writeState(dir, win));
    CHECK(stateMagic(dir) == "BTSLSV08");
    const std::string toFree = bytesOf(dir / "state.bin");
    REQUIRE(toFree.size() == good.size() + sizeof(std::uint32_t));
    CHECK(toFree.substr(0, at) == good.substr(0, at));
    CHECK(toFree[at] == '\3');
    REQUIRE(readState(dir, back, true));
    CHECK(back.source == win.source);
    win.source.bytes = 4321;
    REQUIRE(writeState(dir, win));
    const std::string begun = bytesOf(dir / "state.bin");
    REQUIRE(begun.size() == toFree.size() + sizeof(std::uint64_t));
    CHECK(begun[at] == '\4');
    REQUIRE(readState(dir, back, true));
    CHECK(back.source == win.source);
    // cut short anywhere in the record: none read where it begins, else
    // damaged
    for (std::size_t n = at; n < begun.size(); n++) {
      write(begun.substr(0, n));
      INFO("cut to " << n << " bytes of " << begun.size());
      if (n == at) {
        REQUIRE(readState(dir, back, true));
        CHECK_FALSE(back.source.toFree);
      } else {
        CHECK_FALSE(readState(dir, back, true));
      }
    }
    write(begun + '\0');
    CHECK_FALSE(readState(dir, back, true));
    // a window under the least (kSlideMinWindow), and a byte no record has
    std::string low = toFree;
    const std::uint32_t tooFew = 1;
    low.replace(at + 1 + 2 * sizeof(std::uint64_t) + 2 * sizeof(std::uint32_t),
                sizeof(std::uint32_t), reinterpret_cast<const char*>(&tooFew), sizeof(tooFew));
    write(low);
    CHECK_FALSE(readState(dir, back, true));
    std::string five = toFree;
    five[at] = '\5';
    write(five);
    CHECK_FALSE(readState(dir, back, true));
    // written again without it: the record of a search that keeps every level
    win.source.window = 0;
    win.source.bytes = 0;
    REQUIRE(writeState(dir, win));
    CHECK(bytesOf(dir / "state.bin") == good);
  }

  // every earlier state: written under its own signature and read back
  // with no cut and no wall
  const auto earlier = [&](const char* magic, const SavedSearch& was) {
    INFO(magic);
    REQUIRE(writeState(dir, was));
    CHECK(stateMagic(dir) == magic);
    SavedSearch read;
    REQUIRE(readState(dir, read, true));
    CHECK(read.window == was.window);
    CHECK(read.met == was.met);
    CHECK(read.visited == was.visited);
    CHECK(read.visitedSets == was.visitedSets);
    CHECK(read.goalVisitedSets == was.goalVisitedSets);
    CHECK(read.offloadDirs == was.offloadDirs);
    for (int i = 0; i < 2; i++) {
      CHECK(read.side[i].depth == was.side[i].depth);
      if (!was.met) {
        CHECK(read.side[i].cur == was.side[i].cur);
        CHECK(read.side[i].stored == was.side[i].stored);
      }
      CHECK(read.side[i].carriedFrom == 0);
      CHECK(read.side[i].wall.empty());
    }
    CHECK(read.carriedVisited == 0);
    CHECK_FALSE(read.source.toFree);
  };
  SavedSearch keeping;
  keeping.problemKey = 7;
  keeping.searchKey = 9;
  keeping.visited = 500;
  keeping.fileNumber = 20;
  keeping.side[0] = {5, "000010.keys", "000011.keys", {{1, "000001.keys"}, {2, "000002.keys"}}, {}};
  keeping.visitedSets = {"000014.keys"};
  earlier("BTSLSV01", keeping);
  keeping.nested = true;
  keeping.bidirectional = true;
  keeping.side[1] = {4, "000012.keys", "000013.keys", {{1, "000003.keys"}}, {}};
  keeping.goalVisitedSets = {"000015.keys"};
  earlier("BTSLSV02", keeping);
  SavedSearch away = keeping;
  away.offloadDirs = {off.string()};
  away.side[0].storedAt = {1, 0};
  away.side[1].storedAt = {1};
  earlier("BTSLSV05", away);
  SavedSearch windowed = plainMoved;
  windowed.offloadDirs.clear();
  for (sliding::detail::SavedSide& side : windowed.side) {
    side.prevAt = 0;
    side.storedAt.clear();
  }
  earlier("BTSLSV03", windowed);
  earlier("BTSLSV07", plainMoved);
  SavedSearch met = windowed;
  met.met = true;
  met.meeting.places.resize(2);
  met.meeting.places[0].x = 1;
  met.meeting.places[0].y = 2;
  met.meeting.places[1].x = 3;
  met.meeting.places[1].y = 4;
  met.alike = {0, 1};
  earlier("BTSLSV06", met);
  // The meeting of a search with a cut: BTSLSV09, the cuts and the count
  // after what BTSLSV06 holds; the walls are not kept (none is used).
  SavedSearch carriedMet = st;
  carriedMet.met = true;
  carriedMet.meeting = met.meeting;
  carriedMet.alike = met.alike;
  carriedMet.side[0].depth = 12;
  carriedMet.firstHalf = {met.meeting, met.meeting};
  REQUIRE(writeState(dir, carriedMet));
  CHECK(stateMagic(dir) == "BTSLSV09");
  {
    SavedSearch read;
    REQUIRE(readState(dir, read, true));
    CHECK(read.met);
    CHECK(read.window == 3);
    CHECK(read.visited == 1000);
    CHECK(read.carriedVisited == 600);
    CHECK(read.side[0].depth == 12);
    CHECK(read.side[1].depth == 8);
    CHECK(read.side[0].carriedFrom == 9);
    CHECK(read.side[1].carriedFrom == 8);
    CHECK(read.side[0].wall.empty());
    CHECK(read.side[1].wall.empty());
    CHECK(read.alike == met.alike);
    CHECK(read.firstHalf.size() == 2);
    CHECK(sliding::detail::savedText(read).find(
              "carried on as the relaxed puzzle's from 9 + 8 moves deep, 600 arrangements "
              "visited before") != std::string::npos);
    CHECK(read.source == st.source);
    // what BTSLSV06 holds, then the two cuts, the count and the saved
    // search still to be deleted
    const std::string bytes = bytesOf(dir / "state.bin");
    REQUIRE(writeState(dir, met));
    const std::string plain = bytesOf(dir / "state.bin");
    const std::size_t source = sourceBytes;
    REQUIRE(bytes.size() == plain.size() + 2 * sizeof(std::uint32_t) + sizeof(std::uint64_t) +
                                source + std::size_t{2} * 2 * (3 * sizeof(std::int32_t) + 1));
    // cut short anywhere in what it adds (but where the saved search still
    // to be deleted begins: the meeting without one), and damaged
    const std::size_t tail =
        bytes.size() - 2 * sizeof(std::uint32_t) - sizeof(std::uint64_t) - source;
    for (std::size_t n = tail; n < bytes.size(); n++) {
      write(bytes.substr(0, n));
      INFO("cut to " << n << " bytes of " << bytes.size());
      if (n == bytes.size() - source) {
        REQUIRE(readState(dir, read, true));
        CHECK_FALSE(read.source.toFree);
        CHECK(read.side[0].carriedFrom == 9);
      } else {
        CHECK_FALSE(readState(dir, read, true));
      }
    }
    const auto damagedMet = [&](const char* what, const std::function<void(SavedSearch&)>& change) {
      INFO(what);
      SavedSearch bad = carriedMet;
      change(bad);
      REQUIRE(writeState(dir, bad));
      CHECK_FALSE(readState(dir, read, true));
    };
    damagedMet("a cut deeper than the end", [](SavedSearch& b) { b.side[1].carriedFrom = 9; });
    damagedMet("more visited before than in all", [](SavedSearch& b) { b.carriedVisited = 1001; });
    damagedMet("a saved search to delete that was not as deep as the cut",
               [](SavedSearch& b) { b.source.depth[1] = 7; });
    write(bytes);
    REQUIRE(readState(dir, read, true));
    // with none to delete: as it was before there was such a thing
    SavedSearch done = carriedMet;
    done.source = {};
    REQUIRE(writeState(dir, done));
    CHECK(stateMagic(dir) == "BTSLSV09");
    CHECK(bytesOf(dir / "state.bin") == bytes.substr(0, bytes.size() - source));
    REQUIRE(readState(dir, read, true));
    CHECK_FALSE(read.source.toFree);
    CHECK(read.side[0].carriedFrom == 9);
  }
  // without the cuts it is BTSLSV06, as it was; but BTSLSV09 while it has
  // the saved search it was made from to delete (a window of the board's
  // own keys, met)
  SavedSearch plainMet = carriedMet;
  for (sliding::detail::SavedSide& side : plainMet.side) {
    side.carriedFrom = 0;
  }
  plainMet.carriedVisited = 0;
  REQUIRE(writeState(dir, plainMet));
  CHECK(stateMagic(dir) == "BTSLSV09");
  {
    SavedSearch read;
    REQUIRE(readState(dir, read, true));
    CHECK(read.met);
    CHECK(read.source == st.source);
    CHECK(read.side[0].carriedFrom == 0);
  }
  plainMet.source = {};
  REQUIRE(writeState(dir, plainMet));
  CHECK(stateMagic(dir) == "BTSLSV06");
  REQUIRE(writeState(dir, carriedMet));
  // BTSLSV04, which no build writes any more: the meeting, read
  {
    REQUIRE(writeState(dir, met));
    std::string before = bytesOf(dir / "state.bin");
    // one path where BTSLSV06 has three counts: the first alone
    before.replace(0, 8, "BTSLSV04");
    before.resize(before.size() - 2 * sizeof(std::uint32_t));
    write(before);
    SavedSearch read;
    REQUIRE(readState(dir, read, true));
    CHECK(read.met);
    CHECK(read.side[0].carriedFrom == 0);
  }
  // a state of no signature this version knows
  write("SLSTATE8" + good.substr(8));
  CHECK_FALSE(readState(dir, back, true));
}

namespace {

// How a full search carried on as the relaxed puzzle's is run against the
// oracle (carriedOnAsOracle).
struct CarryRun {
  // SlideSettings::parts, the threads, and whether every set goes to a file
  // as it is made (the levels and their runs on the disk)
  unsigned int parts = 1;
  unsigned int threads = 3;
  bool onDisk = false;
  unsigned int wallExtra = 1;
  unsigned int window = 3;
  // Stopped after every level by the depth limit and carried on; else in
  // one run, saved at every level.
  bool stepped = true;
  // Before the level of this number is made (0: the first after the
  // switch; -1: never), a run that makes it in three parts is stopped in
  // its second pass, by a pause (the search saved as it was) or an abort
  // (the search thrown away, and the switch made again).
  int stopIn = -1;
  StopKind stopKind = StopKind::Pause;
  // Before that level is made, runs whose disk fails at marks further and
  // further into what the level writes, until one gets through.
  int failIn = -1;
  // The saved search is in ranked keys (SlideSettings::ranked; what a solve
  // without Efficiency mode saves by default): the switch is made in one
  // pass a level (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11).
  bool ranked = false;
  // The saved search keeps a window of `window` levels (the later relaxed
  // switch, SlideSettings::relaxedFromWindow: docs/PLAN_FINISHED/
  // SLIDE-SWITCH-PLAN.md, stage 5): the window's levels are all it has, the
  // first level made at each end is looked up in them alone, and the oracle
  // is asked with a wall of that many levels.
  bool fromWindow = false;
};

// What carrying full searches on came to.
struct CarryTally {
  // the searches carried on (one for each board and cut), and the boards of
  // a sweep that had one
  int runs = 0;
  int boards = 0;
  // the levels made after the switch whose sets were compared, the first
  // levels of an end among them, and those of them looked up in a wall,
  // with a guard level, with something found below the newest two levels
  int levels = 0;
  int first = 0;
  int walled = 0;
  int guarded = 0;
  int repeated = 0;
  std::uint64_t repeats = 0;
  // what the lookups found in the levels of a wall (below the window's),
  // arrangements a newer level holds too
  std::uint64_t inWall = 0;
  // how the searches ended
  int met = 0;
  int noPath = 0;
  int common = 0;
  // met with fewer moves than the board's fewest, and with more than the
  // relaxed puzzle's
  int underBoard = 0;
  int overRelaxed = 0;
  // stops and failing disks gone through
  int stops = 0;
  int failures = 0;
  // cuts left out: the oracle's window of three levels misses a repeat
  int outside = 0;
};

void tellCarry(const CarryTally& t) {
  WARN("carried on to the meeting: " << t.runs << " searches"
                                     << (t.boards != 0
                                             ? " on " + std::to_string(t.boards) + " boards"
                                             : std::string())
                                     << ", " << t.levels
                                     << " levels compared with the oracle's, " << t.first
                                     << " of them an end's first (" << t.walled
                                     << " looked up in a wall, " << t.guarded << " with a guard, "
                                     << t.repeated << " with " << t.repeats
                                     << " arrangements found below the newest two levels, "
                                     << t.inWall << " found in the walls' own levels); "
                                     << t.met << " met (" << t.underBoard
                                     << " under the board's fewest, " << t.overRelaxed
                                     << " over the relaxed puzzle's), " << t.common
                                     << " of them at once, " << t.noPath << " without a path; "
                                     << t.stops << " stops and " << t.failures
                                     << " failing disks inside a level; " << t.outside
                                     << " cuts left out");
}

// The oracle's set for level `level` of an end: one of the board's levels
// told relaxed, or one made past the cut; null where it made none.
const std::vector<std::uint64_t>* oracleLevel(const SlideCarriedEnd& end, unsigned int level) {
  if (level <= end.cut) {
    return &end.told.at(level);
  }
  const std::size_t past = level - end.cut - 1;
  return past < end.made.size() ? &end.made[past].keys : nullptr;
}

// Whether every file the state of the saved search in `folder` names is
// there: its window's levels where the state says they are (the search's
// folder or an offload folder), its wall's in the search's own.
bool namedFilesThere(const std::filesystem::path& folder) {
  sliding::detail::SavedSearch st;
  if (!sliding::detail::readState(folder, st, true)) {
    return false;
  }
  bool there = true;
  const auto has = [&](const std::filesystem::path& file) {
    there = there && std::filesystem::is_regular_file(file);
  };
  for (int i = 0; i < 2; i++) {
    const sliding::detail::SavedSide& side = st.side[i];
    has(sliding::detail::levelPath(folder, st, i, sliding::detail::SavedLevel::Cur));
    if (!side.prev.empty()) {
      has(sliding::detail::levelPath(folder, st, i, sliding::detail::SavedLevel::Prev));
    }
    for (std::size_t k = 0; k < side.stored.size(); k++) {
      has(sliding::detail::storedPath(folder, st, i, k));
    }
    for (const auto& [level, name] : side.wall) {
      has(folder / name);
    }
  }
  return there;
}

// The state of a carried-on search in `carried` against the oracle's run:
// each end's cut; its window whole; a wall only while the end stands at
// its cut, its files the search's own folder's; every level file it names
// the oracle's set for that level, read where the state says it is
// (`compared`: the files read so far, each once, with the end and level it
// stood for); with `only`, nothing else in the folder. The ends' depths.
std::array<unsigned int, 2> carriedStateAsOracle(
    const std::filesystem::path& carried, const SlideCarriedRun& run, unsigned int window,
    bool only, std::map<std::string, std::pair<int, unsigned int>>& compared) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(carried, st, true));
  CHECK(stateMagic(carried) == "BTSLSV08");
  CHECK_FALSE(st.met);
  CHECK(st.window == window);
  CHECK(st.bidirectional);
  std::size_t named = 0;
  for (int i = 0; i < 2; i++) {
    INFO((i == 0 ? "the start end" : "the goal end"));
    const sliding::detail::SavedSide& side = st.side[i];
    const SlideCarriedEnd& oracle = i == 0 ? run.start : run.goal;
    CHECK(side.carriedFrom == oracle.cut);
    REQUIRE(side.depth >= oracle.cut);
    // each level with the file it is in
    std::vector<std::pair<unsigned int, std::filesystem::path>> levels;
    levels.emplace_back(
        side.depth, sliding::detail::levelPath(carried, st, i, sliding::detail::SavedLevel::Cur));
    if (side.depth >= 1) {
      levels.emplace_back(side.depth - 1, sliding::detail::levelPath(
                                              carried, st, i, sliding::detail::SavedLevel::Prev));
    }
    // (the newest level is never moved)
    CHECK(side.curAt == 0);
    // the window's levels before the newest two, each once, in order
    const unsigned int inWindow = std::min(window, side.depth + 1);
    CHECK(side.stored.size() == inWindow - std::min(2U, side.depth + 1));
    for (std::size_t k = 0; k < side.stored.size(); k++) {
      CHECK(side.stored[k].first == side.depth + 1 - inWindow + k);
      levels.emplace_back(side.stored[k].first, sliding::detail::storedPath(carried, st, i, k));
    }
    // the wall: just below the window, in the search's own folder, and gone
    // with the end's first level
    if (side.depth != oracle.cut) {
      CHECK(side.wall.empty());
    }
    for (std::size_t k = 0; k < side.wall.size(); k++) {
      CHECK(side.wall[k].first + window + (side.wall.size() - 1 - k) == side.depth);
      CHECK(std::filesystem::path(side.wall[k].second).filename().string() ==
            side.wall[k].second);
      levels.emplace_back(side.wall[k].first, carried / side.wall[k].second);
    }
    for (const auto& [level, file] : levels) {
      const std::string name = file.filename().string();
      INFO("level " << level << ", " << file.string());
      named++;
      const auto [seen, fresh] = compared.try_emplace(name, i, level);
      CHECK(seen->second == std::pair<int, unsigned int>(i, level));
      if (!fresh) {
        continue;
      }
      const std::vector<std::uint64_t>* expected = oracleLevel(oracle, level);
      REQUIRE(expected != nullptr);
      const std::vector<std::uint64_t> keys = relaxedKeysOf(file);
      CHECK(keys == *expected);
    }
  }
  if (only) {
    CHECK(filesIn(carried) == named + 1);
  }
  return {st.side[0].depth, st.side[1].depth};
}

// What an end's first level found in the levels below its newest two
// (SlideSearch::wallRepeats) against the oracle: the levels looked in (the
// end's own, as many as the first level can come back to and `wallExtra`
// more, or all it has), the guard where there are more than it can come
// back to and they are not the end's every level, and for each level
// exactly the oracle's counts: the arrangements found there and in no
// newer level, those a move that can be made backwards reached and those a
// one-way move reached, and all that each of the two lookups found in the
// level itself, the wall's levels among them.
void wallRepeatsAsOracle(const SlideWallRepeats& found, const SlideCarriedCheck& c,
                         const SlideCarriedRun& run, unsigned int window, unsigned int wallExtra,
                         CarryTally& t, bool fromWindow = false) {
  INFO("the first level of the " << (found.goalEnd ? "goal" : "start") << " end");
  const SlideCarriedEnd& oracle = found.goalEnd ? run.goal : run.start;
  CHECK(found.cut == oracle.cut);
  REQUIRE(found.cut >= 1);
  REQUIRE_FALSE(oracle.made.empty());
  const unsigned int back = c.emptyCells + 3;
  // (from a search with a window: that window's levels, no more)
  const unsigned int held =
      std::min(found.cut + 1, fromWindow ? window : std::max(window, back + wallExtra));
  const unsigned int looked = std::min(held, back + wallExtra);
  REQUIRE(found.levels.size() == looked - 2);
  CHECK(found.guard == (looked > back && looked <= found.cut));
  const std::vector<SlideCarriedRepeats>& repeats = oracle.made[0].repeats;
  std::uint64_t all = 0;
  for (std::size_t k = 0; k < found.levels.size(); k++) {
    const SlideWallLevel& level = found.levels[k];
    const unsigned int age = static_cast<unsigned int>(k) + 2;
    INFO("level " << level.level << ", " << age << " below the cut");
    CHECK(level.level == found.cut - age);
    const SlideCarriedRepeats told = age < repeats.size() ? repeats[age] : SlideCarriedRepeats{};
    CHECK(level.twoWay == told.twoWay);
    CHECK(level.oneWay == told.byOneWay);
    CHECK(level.inLevel == told.lookedUp);
    all += level.twoWay + level.oneWay;
    // found in a level of the wall proper: below the window's three
    t.inWall += age >= window ? level.inLevel : 0;
  }
  if (found.guard) {
    CHECK(found.levels.back().twoWay + found.levels.back().oneWay == 0);
  }
  t.first++;
  t.walled += found.levels.empty() ? 0 : 1;
  t.guarded += found.guard ? 1 : 0;
  t.repeated += all != 0 ? 1 : 0;
  t.repeats += all;
}

// A full search of the board saved `depth` moves deep (0: a move short of
// its fewest; with CarryRun::fromWindow the board's own search with the
// window, made into the relaxed puzzle's by the later relaxed switch),
// carried on in Efficiency mode as the relaxed puzzle's
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 4) and searched on until its
// ends meet, against the oracle (checkSlideCarriedOn, cut at the saved
// search's depths):
//  - every state the search saves on the way names, for each end, exactly
//    the oracle's sets: the board's levels told relaxed up to the cut, and
//    past it the levels the oracle made, each every arrangement one move
//    from the level before that nothing older holds;
//  - an end's wall is there until its first level is whole and gone after,
//    and the folder then holds the window's levels and the state alone;
//  - the levels are made in the oracle's order, as many at each end;
//  - what each end's first level found in its older levels is what the
//    oracle counts there, the guard's level holding nothing;
//  - the ends meet after the oracle's moves at the oracle's arrangement
//    (at once where the ends hold one in common as they are carried on;
//    or an end runs out where the oracle's does), the moves no more than
//    the board's fewest and no fewer than the relaxed puzzle's;
//  - the saved search that keeps every level is as it was at every stop.
// Only where the oracle's window of three levels sees every repeat (stage
// 1's finding: not on a board where a move takes three to undo). False
// when the cut was left out for that, or the board's search is over before
// `depth` moves. `orderMade` gets the end that made each level a state
// told, in order; `known`, when set, is the oracle's word on the board
// with no cuts asked (its fewest moves), had already.
bool carriedOnAsOracle(const Puzzle& puz, const Problem& pr, const Assembly& start, int grid,
                       unsigned int depth, const CarryRun& asked, const std::filesystem::path& dir,
                       CarryTally& t, std::vector<int>* orderMade = nullptr,
                       const SlideCarriedCheck* known = nullptr) {
  CarryRun how = asked;
  const SlideSearch base = nestedSearch(grid);
  SlideCarriedAsk whole;
  whole.limit = 4000000;
  const SlideCarriedCheck board =
      known != nullptr ? *known : checkSlideCarriedOn(puz, pr, start, base, whole);
  REQUIRE(board.checked);
  // (the later relaxed switch is made only on boards of 1 or 2 empty cells)
  if (how.fromWindow && board.emptyCells > kSlideRelaxedFromWindowCells) {
    return false;
  }
  if (depth == 0) {
    REQUIRE(board.fewestBoard.has_value());
    REQUIRE(*board.fewestBoard >= 2);
    depth = *board.fewestBoard - 1;
  }
  INFO("saved " << depth << " moves deep" << (how.ranked ? " in ranked keys" : "")
                << (how.fromWindow ? " with the window" : "") << "; parts " << how.parts
                << ", threads " << how.threads << (how.onDisk ? ", on the disk" : "")
                << ", wall extra " << how.wallExtra << ", window " << how.window
                << (how.stepped ? ", stepped" : ", in one run"));
  std::filesystem::remove_all(dir);
  SlideSearch full = base;
  full.ranked = how.ranked;
  full.window = how.fromWindow ? how.window : 0;
  full.workDir = dir.string();
  full.maxDepth = depth;
  full.threads = 2;
  CHECK_FALSE(findSlidePath(puz, pr, start, full).has_value());
  if (full.outcome == SlideOutcome::NoPath) {
    // (a board without a path, searched to its end before that depth)
    std::filesystem::remove_all(dir);
    return false;
  }
  REQUIRE(full.outcome == SlideOutcome::Stopped);
  REQUIRE(full.saved);
  REQUIRE(full.rankedKeys == how.ranked);
  const std::filesystem::path fullFolder = dir / searchName(puz, pr, start, full).folder;
  std::array<unsigned int, 2> cuts{};
  if (how.fromWindow) {
    // the depths its state names (its window's levels are all it keeps)
    sliding::detail::SavedSearch w;
    REQUIRE(sliding::detail::readState(fullFolder, w, true));
    REQUIRE(w.window == how.window);
    REQUIRE_FALSE(w.met);
    cuts = {w.side[0].depth, w.side[1].depth};
  } else {
    const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(fullFolder);
    cuts = {static_cast<unsigned int>(files[0].size() - 1),
            static_cast<unsigned int>(files[1].size() - 1)};
  }
  const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
  INFO("cut " << cuts[0] << " moves from the start, " << cuts[1] << " before the goal");

  SlideCarriedAsk ask;
  ask.limit = 4000000;
  ask.fewest = false;
  ask.keepSets = true;
  ask.cuts.push_back({cuts[0], cuts[1]});
  // (from a search with the window: a wall of its levels, no guard)
  ask.wallLevels = how.fromWindow ? how.window : 0;
  const SlideCarriedCheck c = checkSlideCarriedOn(puz, pr, start, base, ask);
  REQUIRE(c.checked);
  REQUIRE(c.runs.size() == 1);
  const SlideCarriedRun& run = c.runs[0];
  REQUIRE(run.refused.empty());
  for (const SlideCarriedEnd* end : {&run.start, &run.goal}) {
    for (const SlideCarriedLevel& level : end->made) {
      if (level.outsideWindow != 0) {
        t.outside++;
        std::filesystem::remove_all(dir);
        return false;
      }
    }
    // (the wall the switch takes is enough: from a search with the window,
    // its levels alone, what the data of answer 2 says of these boards)
    REQUIRE(end->leaked == 0);
  }
  const unsigned int levelsToMake = run.start.levels + run.goal.levels;

  // the search, as Efficiency mode's Continue makes it, to the meeting alone
  const auto mode = [&](unsigned int maxDepth) {
    SlideSearch s = efficiencySearch(grid, dir, true);
    s.window = how.window;
    s.relaxedFromWindow = how.fromWindow;
    s.wallExtra = how.wallExtra;
    s.parts = how.parts;
    s.threads = how.threads;
    s.meetingOnly = true;
    s.maxDepth = maxDepth;
    if (how.onDisk) {
      s.memoryLevelBytes = 1;
    }
    return s;
  };
  const std::filesystem::path carried = dir / searchName(puz, pr, start, mode(0)).folder;
  REQUIRE(carried != fullFolder);
  std::map<std::string, std::pair<int, unsigned int>> compared;
  std::array<unsigned int, 2> depths = cuts;
  // Which end made each level, as the states tell: one level at the most
  // between two states read, made by the end the oracle's order gives (the
  // end whose newest level is the smaller, the start end's when they are
  // as large).
  std::vector<int> order;
  const auto newest = [&](const SlideCarriedEnd& end, unsigned int made) {
    return made == 0 ? end.edge : end.made.at(made - 1).size;
  };
  const auto grown = [&](const std::array<unsigned int, 2>& now) {
    if (now == depths) {
      return;
    }
    const int end = now[0] > depths[0] ? 0 : 1;
    CHECK(end == (newest(run.goal, depths[1] - cuts[1]) < newest(run.start, depths[0] - cuts[0])
                      ? 1
                      : 0));
    order.push_back(end);
    depths.at(static_cast<std::size_t>(end))++;
    CHECK(now == depths);
  };
  // how the search ended, against the oracle
  const auto ended = [&](const SlideSearch& s) {
    CHECK(snapshot(fullFolder) == was);
    // (asked for the meeting alone, or run out: the search is over)
    CHECK_FALSE(std::filesystem::exists(carried));
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
    if (run.noPath) {
      CHECK(s.outcome == SlideOutcome::NoPath);
      CHECK_FALSE(s.meeting.has_value());
      CHECK(s.depth == depth + levelsToMake);
      t.noPath++;
      return;
    }
    REQUIRE(run.met.has_value());
    REQUIRE(s.outcome == SlideOutcome::Met);
    REQUIRE(s.meeting.has_value());
    CHECK(s.depth == *run.met);
    CHECK(s.meeting->fromStart == cuts[0] + run.start.levels);
    CHECK(s.meeting->fromGoal == cuts[1] + run.goal.levels);
    CHECK(s.meeting->relaxed);
    // the cuts it was carried on from, and what the board's search had
    // visited by then (stage 5)
    CHECK(s.meeting->carriedFrom == cuts);
    CHECK(s.carriedFrom == cuts);
    CHECK(s.carriedVisited == full.visited);
    REQUIRE(run.meetingPlaces.size() == s.meeting->board.xs().size());
    for (unsigned int piece = 0; piece < run.meetingPlaces.size(); piece++) {
      INFO("piece " << piece);
      CHECK(s.meeting->board.getX(piece) == run.meetingPlaces[piece][0]);
      CHECK(s.meeting->board.getY(piece) == run.meetingPlaces[piece][1]);
      CHECK(s.meeting->board.getZ(piece) == run.meetingPlaces[piece][2]);
    }
    // the bracket (C4): no fewer than the relaxed puzzle's, no more than the board's
    if (board.fewestBoard) {
      CHECK(*run.met <= *board.fewestBoard);
      t.underBoard += *run.met < *board.fewestBoard ? 1 : 0;
    }
    if (board.fewestRelaxed) {
      CHECK(*run.met >= *board.fewestRelaxed);
      t.overRelaxed += *run.met > *board.fewestRelaxed ? 1 : 0;
    }
    t.met++;
    if (run.commonBefore != 0) {
      CHECK(levelsToMake == 0);
      CHECK(s.visited == full.visited);
      t.common++;
    }
  };
  // each end's first level, as the run that made it tells it
  std::vector<SlideWallRepeats> firsts;
  const auto firstLevels = [&](const SlideSearch& s) {
    for (const SlideWallRepeats& found : s.wallRepeats) {
      wallRepeatsAsOracle(found, c, run, how.window, how.wallExtra, t, how.fromWindow);
      firsts.push_back(found);
    }
  };
  bool over = false;

  if (!how.stepped) {
    // in one run, saved at every level: each save read as it is written
    SlideSearch s = mode(0);
    s.autosaveEveryLevel = true;
    bool told = false;
    unsigned int lines = 0;
    unsigned int gone = 0;
    s.onLog = [&](LogLevel, const std::string& line) {
      if (line.starts_with("Saved the search's state in ")) {
        grown(carriedStateAsOracle(carried, run, how.window, false, compared));
      }
      told = told || line.find(" is carried on as the relaxed puzzle's search with a window of ") !=
                         std::string::npos;
      // Whatever the search is doing as it tells a line (a level made and
      // its wall let go, a level out of the window, a save under way), the
      // state on the disk names only files that are there: a run killed
      // here is carried on. (Until the meeting, which takes the levels.)
      if (told && std::filesystem::exists(carried / "state.bin") &&
          line.find("The two ends of the search") == std::string::npos) {
        lines++;
        gone += namedFilesThere(carried) ? 0 : 1;
      }
    };
    CHECK_FALSE(findSlidePath(puz, pr, start, s).has_value());
    CHECK(told);
    CHECK(lines >= 2);
    CHECK(gone == 0);
    CHECK(s.relaxedSearch);
    CHECK(s.convertedFrom == fullFolder.string());
    CHECK(s.convertedWindow == (how.fromWindow ? how.window : 0));
    firstLevels(s);
    ended(s);
    over = true;
  }
  for (unsigned int k = 0; !over; k++) {
    INFO("carried on to " << depth + k << " moves");
    const unsigned int making = static_cast<unsigned int>(order.size());
    // The level about to be made is cut short first, or its disk fails: the
    // search is as it was after, and goes on to the same levels.
    if (k > 0 && how.stopIn >= 0 && making == static_cast<unsigned int>(how.stopIn)) {
      const StopSource stop;
      SlideSearch s = mode(depth + k);
      s.parts = 3;
      s.stop = stop.token();
      unsigned int passes = 0;
      s.onPart = [&](unsigned int pass, unsigned int) {
        passes++;
        if (pass == 1) {
          stop.request(how.stopKind);
        }
      };
      CHECK_FALSE(findSlidePath(puz, pr, start, s).has_value());
      // (a level of too few arrangements is made at once: no pass to stop in)
      if (passes >= 2) {
        const bool abort = how.stopKind == StopKind::Abort;
        CHECK(s.outcome == SlideOutcome::Stopped);
        CHECK(s.saved == !abort);
        CHECK(s.depth == depth + k - 1);
        CHECK(snapshot(fullFolder) == was);
        t.stops++;
        if (abort) {
          // thrown away, the search it was made from kept: made again
          CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
          compared.clear();
          depths = cuts;
          order.clear();
          firsts.clear();
          k = static_cast<unsigned int>(-1);
          // (stopped once: the levels are made whole from here)
          how.stopIn = -1;
          continue;
        }
        CHECK(carriedStateAsOracle(carried, run, how.window, true, compared) == depths);
      } else if (s.outcome != SlideOutcome::Stopped) {
        firstLevels(s);
        ended(s);
        break;
      } else {
        grown(carriedStateAsOracle(carried, run, how.window, true, compared));
        firstLevels(s);
        continue;
      }
    }
    if (k > 0 && how.failIn >= 0 && making == static_cast<unsigned int>(how.failIn)) {
      bool through = false;
      for (std::uint64_t mark = 1; !through && mark < (std::uint64_t{1} << 30);
           mark += mark / 2 + 1) {
        INFO("the disk fails after " << mark << " bytes");
        SlideSearch s = mode(depth + k);
        s.memoryLevelBytes = 1;
        s.failWriteAt = mark;
        CHECK_FALSE(findSlidePath(puz, pr, start, s).has_value());
        CHECK(snapshot(fullFolder) == was);
        if (s.outcome != SlideOutcome::Disk) {
          through = true;
          if (s.outcome == SlideOutcome::Stopped) {
            grown(carriedStateAsOracle(carried, run, how.window, true, compared));
            firstLevels(s);
          } else {
            firstLevels(s);
            ended(s);
            over = true;
          }
          break;
        }
        // saved at its last whole level, or left as it was last saved: the
        // state names what is there, the levels before the one that failed
        CHECK(s.saved);
        CHECK_FALSE(s.fromSavedRefused);
        CHECK(carriedStateAsOracle(carried, run, how.window, false, compared) == depths);
        t.failures++;
      }
      CHECK(through);
      continue;
    }
    SlideSearch s = mode(depth + k);
    SlideLog log;
    log.watch(s);
    CHECK_FALSE(findSlidePath(puz, pr, start, s).has_value());
    CHECK(s.relaxedSearch);
    CHECK(s.resumed);
    CHECK(s.convertedFrom == (k == 0 ? fullFolder.string() : std::string()));
    CHECK(s.convertedWindow == (k == 0 && how.fromWindow ? how.window : 0));
    firstLevels(s);
    if (s.outcome != SlideOutcome::Stopped) {
      ended(s);
      break;
    }
    REQUIRE(s.saved);
    CHECK(s.depth == depth + k);
    CHECK(snapshot(fullFolder) == was);
    const std::array<unsigned int, 2> before = depths;
    grown(carriedStateAsOracle(carried, run, how.window, true, compared));
    CHECK(depths[0] + depths[1] == depth + k);
    if (k == 0) {
      CHECK(depths == cuts);
      CHECK(s.wallRepeats.empty());
      CHECK(s.visited == full.visited);
      continue;
    }
    // one level more, at one end; its first, where it stood at its cut
    REQUIRE(order.size() == making + 1);
    const auto end = static_cast<std::size_t>(order.back());
    const bool first = before.at(end) == cuts.at(end) && cuts.at(end) != 0;
    REQUIRE(s.wallRepeats.size() == (first ? 1U : 0U));
    if (first) {
      CHECK(s.wallRepeats[0].goalEnd == (end == 1));
      CHECK(log.says(std::string("The first level the ") + (end == 1 ? "goal" : "start") +
                     " end made after it was carried on from " + std::to_string(cuts.at(end)) +
                     " moves deep was looked up, every arrangement of it, in "));
    }
  }

  // the levels the states told: the oracle's order, as many at each end,
  // all but the last made (the one that met or came out empty)
  const std::array<unsigned int, 2> toMake = {run.start.levels, run.goal.levels};
  CHECK(order.size() + (levelsToMake == 0 ? 0 : 1) == levelsToMake);
  CHECK(depths[0] <= cuts[0] + toMake[0]);
  CHECK(depths[1] <= cuts[1] + toMake[1]);
  // each end's first level told once, where it made one past a cut
  for (int end = 0; end < 2; end++) {
    const auto of = static_cast<std::size_t>(end);
    const auto told = std::ranges::count_if(
        firsts, [&](const SlideWallRepeats& f) { return f.goalEnd == (end == 1); });
    CHECK(told == (toMake.at(of) > 0 && cuts.at(of) > 0 ? 1 : 0));
  }
  t.runs++;
  t.levels += static_cast<int>(order.size());
  if (orderMade != nullptr) {
    *orderMade = order;
  }
  CHECK(snapshot(fullFolder) == was);
  std::filesystem::remove_all(dir);
  return true;
}

// carriedOnAsOracle on a board of the tests.
bool carriedOnAsOracleOf(const GridBoard& g, int grid, unsigned int depth, const CarryRun& how,
                         const std::filesystem::path& dir, CarryTally& t,
                         std::vector<int>* orderMade = nullptr) {
  return carriedOnAsOracle(g.puz, g.pr(), *g.start, grid, depth, how, dir, t, orderMade);
}

// A generated board carried on from depths of its own: a move short of its
// fewest and about half of them (a board without a path: `deep` and half of
// it), each run another way (stopped after every level or in one run, in 1
// to 3 parts, on one thread or several, in memory or on the disk, by
// `turn`). Nothing where the board has no relaxed puzzle or too many
// arrangements. How many searches were carried on.
int sweptAsOracle(const GridBoard& g, int grid, unsigned int deep, unsigned int turn,
                  const std::filesystem::path& dir, CarryTally& t, bool fromWindow = false) {
  SlideCarriedAsk whole;
  whole.limit = 300000;
  const SlideCarriedCheck board =
      checkSlideCarriedOn(g.puz, g.pr(), *g.start, nestedSearch(grid), whole);
  // (nor where a move or none takes the start to the goal: nothing to carry
  // on; nor where the relaxed puzzle's start is its goal: its search ends at
  // once with that path, not a meeting; nor, from a search with the window,
  // a board of 3 or more empty cells, where that switch is refused)
  if (!board.checked || (board.fewestBoard && *board.fewestBoard < 2) ||
      (board.fewestRelaxed && *board.fewestRelaxed == 0) ||
      (fromWindow && board.emptyCells > kSlideRelaxedFromWindowCells)) {
    return 0;
  }
  const unsigned int most = board.fewestBoard ? *board.fewestBoard - 1 : deep;
  int runs = 0;
  for (const unsigned int depth : {most, (most + 1) / 2}) {
    if (depth == 0 || (depth != most && runs == 0)) {
      continue;
    }
    CarryRun how;
    how.stepped = (turn + depth) % 2 == 0;
    how.parts = 1 + (turn + depth) % 3;
    how.threads = (turn / 2) % 2 == 0 ? 3 : 1;
    how.onDisk = (turn / 4) % 2 == 1;
    how.fromWindow = fromWindow;
    // (from a search with the window: in ranked keys mostly, in the keys of
    // before every third board)
    how.ranked = fromWindow && turn % 3 != 0;
    runs += carriedOnAsOracle(g.puz, g.pr(), *g.start, grid, depth, how, dir, t, nullptr, &board)
                ? 1
                : 0;
    if (depth == (most + 1) / 2) {
      break;
    }
  }
  t.boards += runs != 0 ? 1 : 0;
  return runs;
}

}  // namespace

// A paused search that keeps every level, carried on in Efficiency mode as
// the relaxed puzzle's, is searched on to its meeting (docs/SLIDE-RELAXED-
// SWITCH-PLAN.md, stage 4): the first level made at each end is looked up
// in the levels taken along, the wall's among them, every arrangement of
// it; the wall goes; and every level made is the oracle's, set for set, to
// the oracle's meeting. On boards with one and two empty cells, with
// copies, with and without a path, cut at their first moves (ends that
// hold their every level), where the first level comes back two levels
// below the cut by a move that can be made backwards (what an ordinary
// level's lookup would take for new), a move short of the fewest, and
// where the two ends hold an arrangement in common as they are carried on
// (a meeting at once); stopped after every level and in one run, in parts,
// with the levels on the disk.
TEST_CASE("sliding: a search carried on as the relaxed puzzle's makes the oracle's levels to "
          "its meeting",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarriedon");
  const std::filesystem::path dir = scratch.path() / "work";
  CarryTally t;
  const CarryRun stepped;
  CarryRun once;
  once.stepped = false;
  CarryRun parts = once;
  parts.parts = 3;
  parts.onDisk = true;
  {
    INFO("walked cell board 4 (one empty cell)");
    const GridBoard g = walkedCellBoard(4, 8);
    CHECK(carriedOnAsOracleOf(g, 3, 3, stepped, dir, t));
    // (the goal end's first level comes back two levels below its cut)
    CHECK(carriedOnAsOracleOf(g, 3, 9, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 9, parts, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 0, once, dir, t));
  }
  {
    INFO("walked cell board 125 (two empty cells)");
    const GridBoard g = walkedCellBoard(125, 8);
    CHECK(carriedOnAsOracleOf(g, 3, 1, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 0, stepped, dir, t));
  }
  {
    INFO("mini heart 1 (two empty cells)");
    const GridBoard g = miniHeartBoard(1, 4);
    CHECK(carriedOnAsOracleOf(g, 6, 7, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 6, 0, parts, dir, t));
  }
  {
    INFO("cell board 14 (no path, two empty cells)");
    const GridBoard g = cellBoard(14, true);
    CHECK(carriedOnAsOracleOf(g, 3, 15, stepped, dir, t));
    // no guard
    CarryRun bare = once;
    bare.wallExtra = 0;
    CHECK(carriedOnAsOracleOf(g, 3, 18, bare, dir, t));
  }
  {
    INFO("the deep cell board (one empty cell)");
    const GridBoard g = deepCellBoard(10);
    CHECK(carriedOnAsOracleOf(g, 3, 5, stepped, dir, t));
  }
  {
    INFO("mini heart 3 with copies");
    CHECK(carriedOnAsOracleOf(miniHeartBoard(3, 4, true), 6, 5, once, dir, t));
  }
  {
    // an arrangement in both ends as they are carried on: met at once
    INFO("mini heart 24 (two empty cells), a move short of its fewest");
    CHECK(carriedOnAsOracleOf(miniHeartBoard(24, 4), 6, 0, stepped, dir, t));
    INFO("walked cell board 125 with 12 legs, a move short of its fewest");
    CHECK(carriedOnAsOracleOf(walkedCellBoard(125, 12), 3, 0, once, dir, t));
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    CHECK(carriedOnAsOracle(heart, heart.getProblem(0), start, 6, 1, stepped, dir, t));
    CHECK(carriedOnAsOracle(heart, heart.getProblem(0), start, 6, 2, stepped, dir, t));
  }
  {
    // levels of hundreds: arrangements found two levels below the cut that
    // the wall's own levels hold too (what its lookups find there is told)
    INFO("wide heart with copies");
    CHECK(carriedOnAsOracleOf(wideHeartBoard(true, 3), 6, 12, once, dir, t));
  }
  {
    // (stage 11) the saved search in ranked keys, switched in one pass a
    // level: the same levels, walls and meetings
    CarryRun rankedStepped = stepped;
    rankedStepped.ranked = true;
    CarryRun rankedOnce = once;
    rankedOnce.ranked = true;
    CarryRun rankedParts = parts;
    rankedParts.ranked = true;
    INFO("saved in ranked keys");
    CHECK(carriedOnAsOracleOf(walkedCellBoard(4, 8), 3, 9, rankedStepped, dir, t));
    CHECK(carriedOnAsOracleOf(walkedCellBoard(125, 8), 3, 0, rankedStepped, dir, t));
    CHECK(carriedOnAsOracleOf(miniHeartBoard(1, 4), 6, 7, rankedParts, dir, t));
    CHECK(carriedOnAsOracleOf(deepCellBoard(10), 3, 5, rankedStepped, dir, t));
    CHECK(carriedOnAsOracleOf(miniHeartBoard(3, 4, true), 6, 5, rankedOnce, dir, t));
    CHECK(carriedOnAsOracleOf(miniHeartBoard(24, 4), 6, 0, rankedStepped, dir, t));
    CHECK(carriedOnAsOracleOf(wideHeartBoard(true, 3), 6, 12, rankedOnce, dir, t));
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    CHECK(carriedOnAsOracle(heart, heart.getProblem(0), start, 6, 2, rankedStepped, dir, t));
  }
  tellCarry(t);
  CHECK(t.outside == 0);
  CHECK(t.runs == 25);
  CHECK(t.levels >= 30);
  CHECK(t.inWall >= 1);
  CHECK(t.walled >= 8);
  CHECK(t.guarded >= 1);
  CHECK(t.repeated >= 4);
  CHECK(t.met >= 12);
  CHECK(t.common >= 3);
  CHECK(t.noPath >= 1);
  CHECK(t.underBoard >= 2);
  CHECK(t.overRelaxed >= 2);
}

// The same on more boards and cuts (stage 4's sweeps): a board with levels
// of hundreds to thousands of arrangements, its levels made in 1 to 5
// parts, on one thread and on eight, in memory and on the disk, with no
// guard, with three levels past the wall's own, with wider windows; then
// generated boards, each from a move short of its fewest and from half of
// them: cell boards with goals they come to, small hearts with and without
// copies, cell boards without a path, boards with blocks of any shape.
TEST_CASE("sliding: more searches carried on as the relaxed puzzle's make the oracle's levels "
          "to their meetings",
          "[sliding][cells][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidecarriedon_more");
  const std::filesystem::path dir = scratch.path() / "work";
  CarryTally t;
  SECTION("levels of hundreds, in parts, on the disk, walls and windows") {
    const GridBoard g = wideHeartBoard(true, 3);
    for (unsigned int parts = 1; parts <= 5; parts++) {
      CarryRun how;
      how.parts = parts;
      how.threads = parts % 2 == 1 ? 1 : 8;
      how.onDisk = parts >= 3;
      how.stepped = parts % 2 == 0;
      CHECK(carriedOnAsOracleOf(g, 6, parts % 2 == 0 ? 15 : 12, how, dir, t));
    }
    CarryRun bare;
    bare.wallExtra = 0;
    bare.threads = 8;
    CHECK(carriedOnAsOracleOf(g, 6, 17, bare, dir, t));
    CarryRun thick;
    thick.wallExtra = 3;
    thick.stepped = false;
    thick.parts = 2;
    CHECK(carriedOnAsOracleOf(g, 6, 17, thick, dir, t));
    for (const unsigned int window : {5U, 6U}) {
      CarryRun wide;
      wide.window = window;
      wide.stepped = window == 5;
      CHECK(carriedOnAsOracleOf(g, 6, 16, wide, dir, t));
    }
    CHECK(carriedOnAsOracleOf(g, 6, 9, CarryRun{}, dir, t));
    tellCarry(t);
    CHECK(t.runs == 10);
    CHECK(t.guarded >= 6);
    CHECK(t.repeats >= 500);
    CHECK(t.inWall >= 20);
  }
  SECTION("cell boards with goals they come to") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 300; seed++) {
      INFO("walked cell board " << seed);
      runs += sweptAsOracle(walkedCellBoard(seed, 8), 3, 0, seed, dir, t);
    }
    tellCarry(t);
    CHECK(runs >= 80);
    CHECK(t.boards >= 50);
    CHECK(t.common >= 1);
    CHECK(t.guarded >= 5);
  }
  SECTION("small hearts") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 24; seed++) {
      for (const bool copies : {false, true}) {
        INFO("mini heart " << seed << ", copies " << copies);
        runs += sweptAsOracle(miniHeartBoard(seed, 4, copies), 6, 0, seed + (copies ? 1 : 0), dir,
                              t);
      }
    }
    tellCarry(t);
    CHECK(runs >= 60);
    CHECK(t.repeated >= 10);
  }
  SECTION("cell boards without a path, and with one") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 240; seed++) {
      INFO("cell board " << seed);
      runs += sweptAsOracle(cellBoard(seed, true), 3, 12, seed, dir, t);
    }
    tellCarry(t);
    CHECK(runs >= 35);
    CHECK(t.noPath >= 15);
    CHECK(t.guarded >= 10);
    CHECK(t.repeated >= 10);
  }
  SECTION("boards with blocks of any shape") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 800; seed++) {
      INFO("pocket board " << seed);
      bool made = false;
      const GridBoard g = pocketBoard(seed, made);
      if (made) {
        runs += sweptAsOracle(g, 3, 8, seed, dir, t);
      }
    }
    tellCarry(t);
    CHECK(runs >= 90);
    CHECK(t.common >= 5);
  }
  CHECK(t.outside == 0);
}

// The later relaxed switch (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 2
// and stage 5): a paused search of the board's own with a window of 3
// levels (named without the relaxed puzzle, as newest moves only saves it),
// carried on as the relaxed puzzle's (SlideSettings::relaxedFromWindow).
// Its window's levels are all it has: the first level made at each end is
// looked up in them alone, with no guard, and against the oracle asked with
// a wall of those 3 levels (checkSlideCarriedOn: nothing older that the
// first level comes back to, the claim the data of answer 2 makes for
// boards of 1 or 2 empty cells) every level made is the oracle's, set for
// set, to the oracle's meeting at its moves. On boards of one and two empty
// cells, with and without a path, with copies, cut at their first moves,
// where the first level comes back two levels below the cut (in the window),
// where the ends hold an arrangement in common as they are carried on; in
// ranked keys (one pass) and in the keys of before (sorted again); stopped
// after every level and in one run, in parts, on the disk, a level stopped
// in its second pass by a pause and by an abort, and a disk failing in one.
TEST_CASE("sliding: a search with a window carried on as the relaxed puzzle's makes the oracle's "
          "levels to its meeting",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefromwindow");
  const std::filesystem::path dir = scratch.path() / "work";
  CarryTally t;
  CarryRun stepped;
  stepped.fromWindow = true;
  stepped.ranked = true;
  CarryRun once = stepped;
  once.stepped = false;
  CarryRun parts = once;
  parts.parts = 3;
  parts.onDisk = true;
  {
    INFO("walked cell board 4 (one empty cell)");
    const GridBoard g = walkedCellBoard(4, 8);
    CHECK(carriedOnAsOracleOf(g, 3, 3, stepped, dir, t));
    // (the goal end's first level comes back two levels below its cut: in
    // the window, which it is looked up in)
    CHECK(carriedOnAsOracleOf(g, 3, 9, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 9, parts, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 0, once, dir, t));
  }
  {
    INFO("walked cell board 125 (two empty cells)");
    const GridBoard g = walkedCellBoard(125, 8);
    CHECK(carriedOnAsOracleOf(g, 3, 1, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 0, stepped, dir, t));
  }
  {
    INFO("mini heart 1 (two empty cells)");
    const GridBoard g = miniHeartBoard(1, 4);
    CHECK(carriedOnAsOracleOf(g, 6, 7, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 6, 0, parts, dir, t));
  }
  {
    INFO("cell board 14 (no path, two empty cells)");
    const GridBoard g = cellBoard(14, true);
    CHECK(carriedOnAsOracleOf(g, 3, 15, stepped, dir, t));
    CHECK(carriedOnAsOracleOf(g, 3, 18, once, dir, t));
  }
  {
    INFO("the deep cell board (one empty cell)");
    CHECK(carriedOnAsOracleOf(deepCellBoard(10), 3, 5, stepped, dir, t));
  }
  {
    INFO("mini heart 3 with copies");
    CHECK(carriedOnAsOracleOf(miniHeartBoard(3, 4, true), 6, 5, once, dir, t));
  }
  {
    // an arrangement in both ends as they are carried on: met at once
    INFO("mini heart 24 (two empty cells), a move short of its fewest");
    CHECK(carriedOnAsOracleOf(miniHeartBoard(24, 4), 6, 0, stepped, dir, t));
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    CHECK(carriedOnAsOracle(heart, heart.getProblem(0), start, 6, 2, stepped, dir, t));
  }
  {
    INFO("wide heart with copies");
    CHECK(carriedOnAsOracleOf(wideHeartBoard(true, 3), 6, 12, once, dir, t));
  }
  {
    // a level stopped in its second pass (a pause, an abort: the search made
    // again from the search with the window, kept), and a disk that fails
    // further and further into a level
    INFO("stopped and failing inside a level");
    CarryRun paused = stepped;
    paused.stopIn = 1;
    CHECK(carriedOnAsOracleOf(walkedCellBoard(4, 8), 3, 9, paused, dir, t));
    CarryRun aborted = paused;
    aborted.stopKind = StopKind::Abort;
    aborted.stopIn = 0;
    CHECK(carriedOnAsOracleOf(miniHeartBoard(1, 4), 6, 7, aborted, dir, t));
    CarryRun failing = stepped;
    failing.failIn = 1;
    CHECK(carriedOnAsOracleOf(cellBoard(14, true), 3, 15, failing, dir, t));
  }
  {
    // saved in the keys of before (a window made by links from a search saved
    // before ranked keys were the default): its levels sorted again as they
    // are written relaxed, the same levels and meetings
    CarryRun before = stepped;
    before.ranked = false;
    CarryRun beforeOnce = once;
    beforeOnce.ranked = false;
    INFO("saved in the keys of before");
    CHECK(carriedOnAsOracleOf(walkedCellBoard(4, 8), 3, 9, before, dir, t));
    CHECK(carriedOnAsOracleOf(miniHeartBoard(1, 4), 6, 7, beforeOnce, dir, t));
    CHECK(carriedOnAsOracleOf(cellBoard(14, true), 3, 15, before, dir, t));
  }
  tellCarry(t);
  CHECK(t.outside == 0);
  CHECK(t.runs == 21);
  CHECK(t.levels >= 30);
  // (no guard: the window's levels are all an end has, and fewer than its
  // first level can come back to)
  CHECK(t.guarded == 0);
  CHECK(t.walled >= 8);
  CHECK(t.repeated >= 2);
  CHECK(t.met >= 10);
  CHECK(t.common >= 1);
  CHECK(t.noPath >= 1);
  CHECK(t.stops >= 1);
  CHECK(t.failures >= 1);
}

// The same on the generated boards of 1 and 2 empty cells (the sweeps of
// stage 4 of the relaxed switch plan, every board of 3 or more left out:
// the switch refuses them): cell boards with goals they come to, small
// hearts with and without copies, cell boards without a path, boards with
// blocks of any shape; each from a move short of its fewest and from half
// of them, in ranked keys and in the keys of before.
TEST_CASE("sliding: more searches with a window carried on as the relaxed puzzle's make the "
          "oracle's levels to their meetings",
          "[sliding][cells][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidefromwindow_more");
  const std::filesystem::path dir = scratch.path() / "work";
  CarryTally t;
  SECTION("cell boards with goals they come to") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 300; seed++) {
      INFO("walked cell board " << seed);
      runs += sweptAsOracle(walkedCellBoard(seed, 8), 3, 0, seed, dir, t, true);
    }
    tellCarry(t);
    CHECK(runs >= 80);
    CHECK(t.boards >= 50);
  }
  SECTION("small hearts") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 24; seed++) {
      for (const bool copies : {false, true}) {
        INFO("mini heart " << seed << ", copies " << copies);
        runs += sweptAsOracle(miniHeartBoard(seed, 4, copies), 6, 0, seed + (copies ? 1 : 0), dir,
                              t, true);
      }
    }
    tellCarry(t);
    CHECK(runs >= 60);
  }
  SECTION("cell boards without a path, and with one") {
    int runs = 0;
    for (unsigned int seed = 1; seed <= 240; seed++) {
      INFO("cell board " << seed);
      runs += sweptAsOracle(cellBoard(seed, true), 3, 12, seed, dir, t, true);
    }
    tellCarry(t);
    CHECK(runs >= 35);
    CHECK(t.noPath >= 10);
  }
  SECTION("boards with blocks of any shape") {
    // (more seeds than stage 4's 800: few of these boards have only 1 or 2
    // empty cells)
    int runs = 0;
    for (unsigned int seed = 1; seed <= 2400; seed++) {
      INFO("pocket board " << seed);
      bool made = false;
      const GridBoard g = pocketBoard(seed, made);
      if (made) {
        runs += sweptAsOracle(g, 3, 8, seed, dir, t, true);
      }
    }
    tellCarry(t);
    CHECK(runs >= 40);
  }
  CHECK(t.outside == 0);
  CHECK(t.guarded == 0);
}

namespace {

// What carried-on searches taken to their paths came to (carriedToPath).
struct PathTally {
  // the searches taken to a path, and the boards of a sweep that had one
  int runs = 0;
  int boards = 0;
  // by the bracket of the moves at the meeting (C4): H the board's fewest;
  // H the relaxed puzzle's fewest and fewer than the board's; H more than
  // the relaxed puzzle's fewest (and no more than the board's)
  int atBoard = 0;
  int atRelaxed = 0;
  int between = 0;
  // the ends met as they were carried on (C5)
  int common = 0;
  // the relaxed puzzle's halves were searched (the path on the board had
  // more than H), and of those, the ones whose path came to fewer moves
  // than H: a relaxed half with fewer than its end's depth
  int relaxedHalves = 0;
  int shortRelaxed = 0;
  // the path has the board's fewest moves; more (r above 0)
  int fewest = 0;
  int added = 0;
};

void tellPaths(const PathTally& t) {
  WARN("taken to their paths: " << t.runs << " searches on " << t.boards
                                         << " boards; H the board's fewest " << t.atBoard
                                         << ", the relaxed puzzle's under the board's "
                                         << t.atRelaxed << ", between " << t.between
                                         << "; met at once " << t.common << "; relaxed halves "
                                         << t.relaxedHalves << ", shorter than H "
                                         << t.shortRelaxed << "; the fewest moves " << t.fewest
                                         << ", more " << t.added);
}

// How a carried-on search is taken to its path (carriedToPath): in one run
// from the switch, or stopped in each of the four halves of its path (by
// what the half's trace says) and carried on there.
struct PathRun {
  unsigned int threads = 3;
  // the half (0 to 3: the first and second on the board, the first and
  // second in the relaxed puzzle) a run is stopped in by a pause, then
  // carried on; -1: none
  int stopIn = -1;
  // the saved search is in ranked keys (CarryRun::ranked)
  bool ranked = false;
};

// A full search of the board saved `depth` moves deep (0: a move short of
// its fewest), carried on in Efficiency mode as the relaxed puzzle's
// (windowFromSaved) and taken to its path, made of the halves of its
// meeting (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 5). The path is the
// board's, from its start to its goals, every step a move (checkGridPath,
// where the board is a GridBoard); its moves are H + r, with H the moves at
// the meeting (SlideSearch::relaxedMoves) and r as told (addedMoves); H
// lies between the relaxed puzzle's fewest and the board's (C4); the path
// has no fewer than the board's fewest moves, and r is 0 only where it has
// exactly those. The search tells its cuts and what was visited before
// them; the log says the carried-on words and never that H is the relaxed
// puzzle's fewest; the full search is as it was, and nothing else stays.
// False where the board has no path, or the cut ends without a meeting.
bool carriedToPath(const Puzzle& puz, const Problem& pr, const Assembly& start, int grid,
                   unsigned int depth, const PathRun& how, const std::filesystem::path& dir,
                   PathTally& t, const GridBoard* g = nullptr,
                   const SlideCarriedCheck* known = nullptr) {
  const SlideSearch base = nestedSearch(grid);
  SlideCarriedAsk whole;
  whole.limit = 4000000;
  const SlideCarriedCheck board =
      known != nullptr ? *known : checkSlideCarriedOn(puz, pr, start, base, whole);
  REQUIRE(board.checked);
  if (!board.fewestBoard || *board.fewestBoard < 2) {
    return false;
  }
  REQUIRE(board.fewestRelaxed.has_value());
  const unsigned int db = *board.fewestBoard;
  const unsigned int dr = *board.fewestRelaxed;
  if (depth == 0) {
    depth = db - 1;
  }
  INFO("saved " << depth << " moves deep" << (how.ranked ? " in ranked keys" : "")
                << "; the board's fewest " << db << ", the relaxed puzzle's " << dr
                << "; stopped in half " << how.stopIn);
  std::filesystem::remove_all(dir);
  SlideSearch full = base;
  full.ranked = how.ranked;
  full.workDir = dir.string();
  full.maxDepth = depth;
  full.threads = 2;
  CHECK_FALSE(findSlidePath(puz, pr, start, full).has_value());
  REQUIRE(full.outcome == SlideOutcome::Stopped);
  REQUIRE(full.saved);
  const std::filesystem::path fullFolder = dir / searchName(puz, pr, start, full).folder;
  const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(fullFolder);
  const std::array<unsigned int, 2> cuts = {static_cast<unsigned int>(files[0].size() - 1),
                                            static_cast<unsigned int>(files[1].size() - 1)};
  const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
  INFO("cut " << cuts[0] << " moves from the start, " << cuts[1] << " before the goal");

  const std::vector<std::string> halves = {"first half: ", "second half: ",
                                           "first half in the relaxed puzzle: ",
                                           "second half in the relaxed puzzle: "};
  const auto mode = [&] {
    SlideSearch s = efficiencySearch(grid, dir, true);
    s.threads = how.threads;
    return s;
  };
  SlideSearch s = mode();
  SlideLog log;
  log.watch(s);
  StopSource stop;
  bool stopped = false;
  if (how.stopIn >= 0) {
    s.stop = stop.token();
    s.onLevel = [&](const std::string& line) {
      if (line.starts_with(halves.at(static_cast<std::size_t>(how.stopIn)))) {
        stop.request(StopKind::Pause);
      }
    };
  }
  std::optional<Separation> path = findSlidePath(puz, pr, start, s);
  if (!path && s.outcome == SlideOutcome::Stopped) {
    // stopped in the half asked for: the meeting (its cuts with it) and the
    // half's own search saved, then carried on there
    REQUIRE(s.meeting.has_value());
    CHECK(s.saved);
    CHECK(stateMagic(s.meeting->saved) == "BTSLSV09");
    CHECK(s.meeting->carriedFrom == cuts);
    CHECK(snapshot(fullFolder) == was);
    stopped = true;
    const std::uint64_t visited = s.visited;
    s = mode();
    log.watch(s);
    std::vector<std::string> trace;
    s.onLevel = [&trace](const std::string& line) { trace.push_back(line); };
    path = findSlidePath(puz, pr, start, s);
    CHECK(s.resumed);
    CHECK(s.visited >= visited);
    // the halves before the one stopped in are not searched again
    for (int before = 0; before < how.stopIn; before++) {
      CHECK(std::ranges::none_of(trace, [&](const std::string& l) {
        return l.starts_with(halves.at(static_cast<std::size_t>(before)));
      }));
    }
  }
  CHECK(stopped == (how.stopIn >= 0));
  if (!path) {
    INFO(s.error);
    CHECK(s.outcome == SlideOutcome::NoPath);
    std::filesystem::remove_all(dir);
    return false;
  }
  CHECK(s.outcome == SlideOutcome::Found);
  CHECK(s.relaxedSearch);
  CHECK(s.convertedFrom == (stopped ? std::string() : fullFolder.string()));
  REQUIRE(s.meeting.has_value());
  const unsigned int h = s.meeting->fromStart + s.meeting->fromGoal;
  const unsigned int moves = path->getMoves();
  INFO("met after " << h << " moves; the path has " << moves);
  CHECK(s.meeting->relaxed);
  CHECK(s.meeting->carriedFrom == cuts);
  CHECK(s.carriedFrom == cuts);
  CHECK(s.carriedVisited == full.visited);
  CHECK(s.visited >= full.visited);
  // the moves, and what is said of them
  CHECK(s.relaxedMoves == h);
  CHECK(moves == h + s.addedMoves);
  CHECK(h >= dr);
  CHECK(h <= db);
  CHECK(moves >= db);
  if (s.addedMoves == 0) {
    CHECK(moves == db);
  }
  if (g != nullptr) {
    checkGridPath(*g, *path);
  }
  const std::string from = std::to_string(cuts[0] + cuts[1]);
  CHECK(log.says("The search was carried on as the relaxed puzzle's from move " + from +
                 ", and the board's fewest moves are at least " + std::to_string(h) +
                 (s.addedMoves == 0
                      ? ": a path with the fewest moves."
                      : ": at most " + std::to_string(s.addedMoves) + " more than the fewest.")));
  CHECK(log.says(" moves deep in the search carried on as the relaxed puzzle's, fewer or more on "
                 "the board)"));
  CHECK_FALSE(log.says("The relaxed puzzle's goal is"));
  CHECK_FALSE(log.says("As many as the relaxed puzzle's"));
  CHECK_FALSE(log.says("moves in the relaxed puzzle, as many or more on the board"));
  CHECK_FALSE(log.says("could not be carried on"));
  // the relaxed puzzle's halves, where the path on the board had more than H
  const bool relaxedToo = log.says(" the board's fewest are at least (the moves at the meeting of "
                                   "the search carried on as the relaxed puzzle's): the relaxed "
                                   "puzzle's halves are searched as well");
  {
    const std::lock_guard<std::mutex> lock(log.m);
    for (const std::string& line : log.lines) {
      const std::string replayed = "The relaxed puzzle's path of ";
      if (line.starts_with(replayed)) {
        const auto relaxedPath = static_cast<unsigned int>(std::stoul(line.substr(replayed.size())));
        CHECK(relaxedPath <= h);
        CHECK(relaxedPath >= dr);
        t.shortRelaxed += relaxedPath < h ? 1 : 0;
      }
    }
  }
  t.relaxedHalves += relaxedToo ? 1 : 0;
  // the full search as it was, and nothing else left
  CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
  CHECK(snapshot(fullFolder) == was);
  std::filesystem::remove_all(dir);
  t.runs++;
  t.atBoard += h == db ? 1 : 0;
  t.atRelaxed += h == dr && h < db ? 1 : 0;
  t.between += h > dr ? 1 : 0;
  t.common += h == depth ? 1 : 0;
  t.fewest += s.addedMoves == 0 ? 1 : 0;
  t.added += s.addedMoves != 0 ? 1 : 0;
  return true;
}

// carriedToPath on a board of the tests.
bool carriedToPathOf(const GridBoard& g, int grid, unsigned int depth, const PathRun& how,
                     const std::filesystem::path& dir, PathTally& t) {
  return carriedToPath(g.puz, g.pr(), *g.start, grid, depth, how, dir, t, &g);
}

}  // namespace

// A paused search that keeps every level, carried on in Efficiency mode as
// the relaxed puzzle's and taken to its path (docs/SLIDE-RELAXED-SWITCH-
// PLAN.md, stage 5): the halves of its meeting are searched on the board
// and, where their path has more moves than the meeting's H, in the relaxed
// puzzle too, the shorter path kept. A relaxed half may have fewer moves
// than its end's depth (H is an upper bound of the relaxed puzzle's moves,
// C4), and a half on the board fewer where the ends met as they were
// carried on (C5): each is taken, never refused as a saved search that
// cannot be carried on. Boards where H is the board's fewest (walked cell
// board 4, mini heart 5), where it is the relaxed puzzle's fewest and under
// the board's (mini heart 20, pocket board 256), where it lies between the
// two (walked cell board 23, pocket board 534, walked cell board 125 with
// 12 legs), and where the relaxed puzzle's halves come to fewer than H
// (walked cell boards 23 and 125, pocket board 534); the ends meeting as
// they were carried on (walked cell board 23 from 3, pocket boards 534 and
// 256 from 2); the deep cell board, where the relaxed puzzle takes as many
// as the board. Then stopped in each of the four halves of mini heart 20's
// path and carried on there.
TEST_CASE("sliding: a search carried on as the relaxed puzzle's is taken to its path",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarriedpath");
  const std::filesystem::path dir = scratch.path() / "work";
  PathTally t;
  const PathRun once;
  CHECK(carriedToPathOf(walkedCellBoard(4, 8), 3, 10, once, dir, t));
  CHECK(carriedToPathOf(miniHeartBoard(5, 4), 6, 4, once, dir, t));
  CHECK(carriedToPathOf(miniHeartBoard(20, 4), 6, 7, once, dir, t));
  CHECK(carriedToPathOf(walkedCellBoard(23, 8), 3, 2, once, dir, t));
  CHECK(carriedToPathOf(walkedCellBoard(23, 8), 3, 3, once, dir, t));
  CHECK(carriedToPathOf(walkedCellBoard(125, 8), 3, 4, once, dir, t));
  CHECK(carriedToPathOf(walkedCellBoard(125, 12), 3, 1, once, dir, t));
  CHECK(carriedToPathOf(deepCellBoard(10), 3, 5, once, dir, t));
  {
    bool made = false;
    const GridBoard g = pocketBoard(534, made);
    REQUIRE(made);
    CHECK(carriedToPathOf(g, 3, 2, once, dir, t));
  }
  {
    bool made = false;
    const GridBoard g = pocketBoard(256, made);
    REQUIRE(made);
    CHECK(carriedToPathOf(g, 3, 2, once, dir, t));
  }
  tellPaths(t);
  CHECK(t.runs == 10);
  CHECK(t.atBoard >= 3);
  CHECK(t.atRelaxed >= 2);
  CHECK(t.between >= 6);
  CHECK(t.common >= 3);
  CHECK(t.shortRelaxed >= 4);
  CHECK(t.fewest >= 3);
  CHECK(t.added >= 4);

  // stopped in each half, by a pause, and carried on there
  PathTally stops;
  for (int half = 0; half < 4; half++) {
    PathRun stopped;
    stopped.stopIn = half;
    stopped.threads = half % 2 == 0 ? 1 : 3;
    CHECK(carriedToPathOf(miniHeartBoard(20, 4), 6, 7, stopped, dir, stops));
  }
  CHECK(stops.runs == 4);
  CHECK(stops.relaxedHalves == 4);

  // (stage 11) the saved search in ranked keys, switched in one pass a
  // level: the same paths, by the same checks
  PathTally ranked;
  PathRun rankedOnce;
  rankedOnce.ranked = true;
  CHECK(carriedToPathOf(walkedCellBoard(4, 8), 3, 10, rankedOnce, dir, ranked));
  CHECK(carriedToPathOf(miniHeartBoard(20, 4), 6, 7, rankedOnce, dir, ranked));
  CHECK(carriedToPathOf(walkedCellBoard(23, 8), 3, 3, rankedOnce, dir, ranked));
  CHECK(carriedToPathOf(walkedCellBoard(125, 12), 3, 1, rankedOnce, dir, ranked));
  CHECK(carriedToPathOf(deepCellBoard(10), 3, 5, rankedOnce, dir, ranked));
  PathRun rankedStopped = rankedOnce;
  rankedStopped.stopIn = 2;
  CHECK(carriedToPathOf(miniHeartBoard(20, 4), 6, 7, rankedStopped, dir, ranked));
  CHECK(ranked.runs == 6);
  CHECK(ranked.between >= 2);
  CHECK(ranked.common >= 1);
  CHECK(ranked.added >= 1);
}

// The same over generated boards, each from a move short of its fewest and
// from half of them: walked cell boards, small hearts with and without
// copies, boards with blocks of any shape. No path claims fewer moves than
// the board's fewest, and none is called the fewest that has more.
TEST_CASE("sliding: more searches carried on as the relaxed puzzle's are taken to their paths",
          "[sliding][cells][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidecarriedpaths");
  const std::filesystem::path dir = scratch.path() / "work";
  PathTally t;
  const auto swept = [&](const GridBoard& g, int grid, unsigned int turn) {
    SlideCarriedAsk whole;
    whole.limit = 300000;
    const SlideCarriedCheck board =
        checkSlideCarriedOn(g.puz, g.pr(), *g.start, nestedSearch(grid), whole);
    if (!board.checked || !board.fewestBoard || *board.fewestBoard < 2) {
      return;
    }
    const unsigned int most = *board.fewestBoard - 1;
    std::vector<unsigned int> depths = {most};
    if ((most + 1) / 2 != most) {
      depths.push_back((most + 1) / 2);
    }
    int runs = 0;
    for (const unsigned int depth : depths) {
      PathRun how;
      how.threads = (turn + depth) % 2 == 0 ? 3 : 1;
      runs += carriedToPath(g.puz, g.pr(), *g.start, grid, depth, how, dir, t, &g, &board) ? 1 : 0;
    }
    t.boards += runs != 0 ? 1 : 0;
  };
  SECTION("cell boards with goals they come to") {
    for (unsigned int seed = 1; seed <= 150; seed++) {
      INFO("walked cell board " << seed);
      swept(walkedCellBoard(seed, 8), 3, seed);
    }
    tellPaths(t);
    CHECK(t.runs >= 40);
    CHECK(t.shortRelaxed >= 2);
  }
  SECTION("small hearts") {
    for (unsigned int seed = 1; seed <= 24; seed++) {
      for (const bool copies : {false, true}) {
        INFO("mini heart " << seed << ", copies " << copies);
        swept(miniHeartBoard(seed, 4, copies), 6, seed + (copies ? 1 : 0));
      }
    }
    tellPaths(t);
    CHECK(t.runs >= 60);
    CHECK(t.atRelaxed >= 4);
  }
  SECTION("boards with blocks of any shape") {
    for (unsigned int seed = 1; seed <= 600; seed++) {
      INFO("pocket board " << seed);
      bool made = false;
      const GridBoard g = pocketBoard(seed, made);
      if (made) {
        swept(g, 3, seed);
      }
    }
    tellPaths(t);
    CHECK(t.runs >= 75);
    CHECK(t.common >= 5);
    CHECK(t.relaxedHalves >= 20);
  }
}

namespace {

// A board's full search saved `depth` moves deep in `dir`, and the oracle's
// run at its cuts, with every set (checkSlideCarriedOn).
struct SavedCut {
  std::filesystem::path fullFolder;
  std::filesystem::path carried;
  std::array<unsigned int, 2> cuts{};
  std::map<std::string, FileSnapshot> was;
  SlideSearch full;
  SlideCarriedCheck oracle;
  [[nodiscard]] const SlideCarriedRun& run() const { return oracle.runs.at(0); }
  [[nodiscard]] const SlideCarriedEnd& end(int which) const {
    return which == 0 ? run().start : run().goal;
  }
};

SavedCut savedCut(const GridBoard& g, int grid, unsigned int depth,
                  const std::filesystem::path& dir) {
  SavedCut out;
  std::filesystem::remove_all(dir);
  out.full = nestedSearch(grid);
  out.full.workDir = dir.string();
  out.full.maxDepth = depth;
  out.full.threads = 2;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, out.full).has_value());
  REQUIRE(out.full.outcome == SlideOutcome::Stopped);
  REQUIRE(out.full.saved);
  out.fullFolder = dir / searchName(g.puz, g.pr(), *g.start, out.full).folder;
  out.carried =
      dir / searchName(g.puz, g.pr(), *g.start, efficiencySearch(grid, dir, false)).folder;
  const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(out.fullFolder);
  out.cuts = {static_cast<unsigned int>(files[0].size() - 1),
              static_cast<unsigned int>(files[1].size() - 1)};
  out.was = snapshot(out.fullFolder);
  SlideCarriedAsk ask;
  ask.limit = 4000000;
  ask.fewest = false;
  ask.keepSets = true;
  ask.cuts.push_back({out.cuts[0], out.cuts[1]});
  out.oracle = checkSlideCarriedOn(g.puz, g.pr(), *g.start, nestedSearch(grid), ask);
  REQUIRE(out.oracle.checked);
  REQUIRE(out.oracle.runs.size() == 1);
  REQUIRE(out.run().refused.empty());
  return out;
}

// The search of `cut` carried on in Efficiency mode, stopped after every
// level, until `end` (0 the start's) has made its first level: that
// level's arrangements, as its file holds them; nothing when the search
// ended before (`last` is the run it ended in). `thinWall` and `wallExtra`
// as SlideSettings has them; the carried-on search made anew.
std::optional<std::vector<std::uint64_t>> firstLevelMade(const GridBoard& g, int grid,
                                                         const SavedCut& cut, int end,
                                                         unsigned int thinWall,
                                                         unsigned int wallExtra,
                                                         const std::filesystem::path& dir,
                                                         SlideSearch& last) {
  std::filesystem::remove_all(cut.carried);
  const unsigned int depth = cut.cuts[0] + cut.cuts[1];
  for (unsigned int k = 0; k < 64; k++) {
    last = efficiencySearch(grid, dir, true);
    last.parts = 1;
    last.wallExtra = wallExtra;
    last.thinWall = thinWall;
    last.meetingOnly = true;
    last.maxDepth = depth + k;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, last).has_value());
    if (last.outcome != SlideOutcome::Stopped) {
      return std::nullopt;
    }
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(cut.carried, st, true));
    const sliding::detail::SavedSide& side = st.side[end];
    if (side.depth == cut.cuts.at(static_cast<std::size_t>(end)) + 1) {
      return relaxedKeysOf(cut.carried / side.cur);
    }
  }
  FAIL("the end never made its first level");
  return std::nullopt;
}

}  // namespace

// The control (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 4): what the wall
// is for. With the first level of an end looked up as any other level is
// (SlideSettings::thinWall 2 and no guard: the arrangements a move that can
// be made backwards reaches in the newest two levels alone, a one-way
// move's in the window), the level is not the oracle's: it holds, besides,
// the arrangements of the end's older levels that the oracle counts two
// levels or more below the cut, taken for new. Looked up in the wall, it is
// the oracle's set. On boards with one and two empty cells, with and
// without a path, with levels of hundreds, and where a one-way move comes
// back two levels as well (which any level's lookup finds). (Of the boards
// the oracle's own control names, walked cell board 4 alone leaks at a
// depth a search stops at, and there in the level that meets, which no
// state holds: the guard's case below is that arrangement.)
TEST_CASE("sliding: the first level of a carried-on search made as any other takes searched "
          "arrangements for new",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_control");
  const std::filesystem::path dir = scratch.path() / "work";
  std::uint64_t leakedInAll = 0;
  const auto control = [&](const char* name, const GridBoard& g, int grid, unsigned int depth,
                           int end, bool oneWayToo) {
    INFO(name << ", saved " << depth << " moves deep, the "
              << (end == 0 ? "start" : "goal") << " end");
    const SavedCut cut = savedCut(g, grid, depth, dir);
    const SlideCarriedEnd& oracle = cut.end(end);
    REQUIRE_FALSE(oracle.made.empty());
    const std::vector<std::uint64_t>& expected = oracle.made[0].keys;
    // what a level looked up as any other misses: found two levels or more
    // below the cut by a move that can be made backwards, three or more by
    // one-way moves alone (the window's third level is looked in for those)
    const std::vector<SlideCarriedRepeats>& repeats = oracle.made[0].repeats;
    std::uint64_t leak = 0;
    std::uint64_t oneWayAtTwo = 0;
    for (std::size_t age = 2; age < repeats.size(); age++) {
      leak += repeats[age].twoWay + (age >= 3 ? repeats[age].oneWay : 0);
      oneWayAtTwo += age == 2 ? repeats[age].oneWay : 0;
    }
    REQUIRE(leak > 0);
    CHECK((oneWayAtTwo > 0) == oneWayToo);
    // (what the oracle's own control counts through a wall of two levels)
    SlideCarriedAsk thin;
    thin.limit = 4000000;
    thin.fewest = false;
    thin.wallLevels = 2;
    thin.cuts.push_back({cut.cuts[0], cut.cuts[1]});
    const SlideCarriedCheck c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, nestedSearch(grid),
                                                    thin);
    REQUIRE(c.checked);
    CHECK((end == 0 ? c.runs[0].start : c.runs[0].goal).leaked == leak + oneWayAtTwo);

    // looked up in the wall: the oracle's level
    SlideSearch last;
    const std::optional<std::vector<std::uint64_t>> walled =
        firstLevelMade(g, grid, cut, end, 0, 1, dir, last);
    REQUIRE(walled.has_value());
    CHECK(*walled == expected);
    // as any other level: the oracle's, and what leaked beside
    const std::optional<std::vector<std::uint64_t>> plain =
        firstLevelMade(g, grid, cut, end, 2, 0, dir, last);
    REQUIRE(plain.has_value());
    CHECK(*plain != expected);
    CHECK(plain->size() == expected.size() + leak);
    CHECK(std::ranges::includes(*plain, expected));
    std::vector<std::uint64_t> extra;
    std::ranges::set_difference(*plain, expected, std::back_inserter(extra));
    CHECK(extra.size() == leak);
    for (const std::uint64_t key : extra) {
      // an arrangement the end had searched, two levels or more below its cut
      bool searched = false;
      for (unsigned int level = 0; level + 2 <= oracle.cut && !searched; level++) {
        searched = std::ranges::binary_search(oracle.told.at(level), key);
      }
      CHECK(searched);
      CHECK_FALSE(std::ranges::binary_search(oracle.told.at(oracle.cut), key));
      CHECK_FALSE(std::ranges::binary_search(oracle.told.at(oracle.cut - 1), key));
    }
    // (told of that run: nothing looked in below the newest two)
    REQUIRE_FALSE(last.wallRepeats.empty());
    CHECK(last.wallRepeats.back().levels.empty());
    CHECK_FALSE(last.wallRepeats.back().guard);
    leakedInAll += leak;
    CHECK(snapshot(cut.fullFolder) == cut.was);
    std::filesystem::remove_all(dir);
  };
  control("the deep cell board", deepCellBoard(10), 3, 5, 1, false);
  control("mini heart 1", miniHeartBoard(1, 4), 6, 6, 0, false);
  control("cell board 14", cellBoard(14, true), 3, 15, 0, false);
  control("wide heart with copies", wideHeartBoard(true, 3), 6, 12, 0, true);
  control("wide heart with copies", wideHeartBoard(true, 3), 6, 12, 1, false);
  WARN("first levels made as any other took " << leakedInAll
                                              << " searched arrangements for new");
  CHECK(leakedInAll >= 50);
}

// The guard (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 4): the oldest level
// an end's first level is looked up in, where that is a level more than the
// first level can come back to, must hold none of its arrangements that no
// newer level holds. Forced here on a board with one empty cell: the first
// level is taken to come back two levels (thinWall 2, where it comes back
// three), so with wallExtra 1 the guard is the level two below the cut,
// which the goal end's first level does come back to. The search refuses
// there: nothing of the carried-on search is left, the search that keeps
// every level is as it was, and the words say how to carry on. Carried on
// again as it is meant, the switch is made again and goes to the oracle's
// meeting. With wallExtra 0 no level is a guard.
TEST_CASE("sliding: a carried-on search whose guard level holds an arrangement refuses and "
          "leaves the saved search",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_guard");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = walkedCellBoard(4, 8);
  const SavedCut cut = savedCut(g, 3, 9, dir);
  REQUIRE(cut.oracle.emptyCells == 1);
  REQUIRE(cut.cuts == std::array<unsigned int, 2>{5, 4});
  // (the goal end's first level: one arrangement two levels below its cut)
  REQUIRE(cut.end(1).made.at(0).repeats.size() == 3);
  REQUIRE(cut.end(1).made[0].repeats[2].twoWay == 1);
  REQUIRE(cut.end(0).made.at(0).repeats.size() == 2);

  // the start end's first level is made (its guard, level 3, holds none);
  // the goal end's finds its guard, level 2, held
  SlideSearch refused;
  CHECK_FALSE(firstLevelMade(g, 3, cut, 1, 2, 1, dir, refused).has_value());
  CHECK(refused.outcome == SlideOutcome::Disk);
  CHECK(refused.fromSavedRefused);
  CHECK(refused.savedUnread);
  CHECK_FALSE(refused.saved);
  CHECK(refused.resumed);
  CHECK(refused.meeting == std::nullopt);
  INFO(refused.error);
  CHECK(refused.error.starts_with(
      "The search carried on as the relaxed puzzle's from a saved search that keeps every level "
      "found 1 arrangement of the first level it made at the goal end in level 2 of that search "
      "and in no newer one: the oldest of the 3 levels the level was looked up in (4 down to 2), "
      "a guard that should hold none"));
  CHECK(refused.error.find("The carried-on search in " + cut.carried.string() +
                           " is deleted, and the saved search it was made from is kept as it "
                           "is: carry it on again with --slide-wall-extra 2, one level more at "
                           "each end.") != std::string::npos);
  REQUIRE(refused.wallRepeats.size() == 1);
  CHECK(refused.wallRepeats[0].goalEnd);
  CHECK(refused.wallRepeats[0].cut == 4);
  CHECK(refused.wallRepeats[0].guard);
  REQUIRE(refused.wallRepeats[0].levels.size() == 1);
  CHECK(refused.wallRepeats[0].levels[0].level == 2);
  CHECK(refused.wallRepeats[0].levels[0].twoWay == 1);
  CHECK(refused.wallRepeats[0].levels[0].oneWay == 0);
  // nothing of the carried-on search, the saved search as it was
  CHECK(foldersIn(dir) == std::set<std::string>{cut.fullFolder.filename().string()});
  CHECK(snapshot(cut.fullFolder) == cut.was);

  // in one run too, the switch and the refusal together, and in parts. As
  // the programs run it: the search would delete the saved search once it
  // no longer needed it (stage 6b), and has not: one end's first level is
  // made, the other's refused, and the saved search is as it was.
  for (const unsigned int parts : {1U, 3U}) {
    INFO(parts << " parts");
    SlideSearch once = efficiencySearch(3, dir, true);
    once.keepSaved = false;
    once.parts = parts;
    once.thinWall = 2;
    once.meetingOnly = true;
    SlideLog log;
    log.watch(once);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, once).has_value());
    CHECK(once.outcome == SlideOutcome::Disk);
    CHECK(once.fromSavedRefused);
    CHECK_FALSE(once.saved);
    CHECK_FALSE(once.freed.has_value());
    CHECK_FALSE(log.says("no longer needs the saved search"));
    CHECK(once.convertedFrom == cut.fullFolder.string());
    // (the start end's first level, then the goal end's)
    REQUIRE(once.wallRepeats.size() == 2);
    CHECK_FALSE(once.wallRepeats[0].goalEnd);
    CHECK(once.wallRepeats[0].guard);
    CHECK(once.wallRepeats[1].goalEnd);
    CHECK(log.says("a guard that should hold none"));
    CHECK_FALSE(log.says("The search is saved"));
    CHECK_FALSE(log.says("could not be saved"));
    CHECK(foldersIn(dir) == std::set<std::string>{cut.fullFolder.filename().string()});
    CHECK(snapshot(cut.fullFolder) == cut.was);
  }

  // no guard asked for: the same thin wall, and the search goes on to its
  // meeting (taking that arrangement for new: the control's case)
  {
    SlideSearch once = efficiencySearch(3, dir, true);
    once.thinWall = 2;
    once.wallExtra = 0;
    once.meetingOnly = true;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, once).has_value());
    CHECK(once.outcome == SlideOutcome::Met);
    CHECK_FALSE(once.fromSavedRefused);
    REQUIRE(once.wallRepeats.size() == 2);
    for (const SlideWallRepeats& found : once.wallRepeats) {
      CHECK_FALSE(found.guard);
      CHECK(found.levels.empty());
    }
    CHECK(foldersIn(dir) == std::set<std::string>{cut.fullFolder.filename().string()});
  }

  // as it is meant: the levels the first level can come back to and the
  // guard below them, which holds none
  {
    SlideSearch last;
    const std::optional<std::vector<std::uint64_t>> walled =
        firstLevelMade(g, 3, cut, 0, 0, 1, dir, last);
    REQUIRE(walled.has_value());
    CHECK(*walled == cut.end(0).made.at(0).keys);
    REQUIRE(last.wallRepeats.size() == 1);
    // the start end, five deep: levels 3, 2 and 1, the last the guard
    CHECK(last.wallRepeats[0].guard);
    CHECK(last.wallRepeats[0].levels.size() == 3);
    // with no guard asked for: levels 3 and 2
    const std::optional<std::vector<std::uint64_t>> bare =
        firstLevelMade(g, 3, cut, 0, 0, 0, dir, last);
    REQUIRE(bare.has_value());
    CHECK(*bare == cut.end(0).made.at(0).keys);
    REQUIRE(last.wallRepeats.size() == 1);
    CHECK_FALSE(last.wallRepeats[0].guard);
    CHECK(last.wallRepeats[0].levels.size() == 2);
  }
  // The run's wallExtra and what the search holds decide together: made
  // with a guard level and carried on with none asked for, that level is
  // not looked in; made without one and carried on asking for one, there is
  // none to look in. No guard either way, and no refusal.
  for (const unsigned int madeWith : {1U, 0U}) {
    INFO("made with wallExtra " << madeWith << ", carried on with " << 1 - madeWith);
    std::filesystem::remove_all(cut.carried);
    SlideSearch made = efficiencySearch(3, dir, true);
    made.wallExtra = madeWith;
    made.maxDepth = 9;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(cut.carried, st, true));
    // (the start end, five deep: its window's three levels and one or two
    // of a wall)
    CHECK(st.side[0].wall.size() == 1 + madeWith);
    SlideSearch on = efficiencySearch(3, dir, false);
    on.wallExtra = 1 - madeWith;
    on.maxDepth = 10;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, on).has_value());
    REQUIRE(on.outcome == SlideOutcome::Stopped);
    REQUIRE(on.wallRepeats.size() == 1);
    CHECK_FALSE(on.wallRepeats[0].goalEnd);
    CHECK_FALSE(on.wallRepeats[0].guard);
    CHECK(on.wallRepeats[0].levels.size() == 2);
    REQUIRE(sliding::detail::readState(cut.carried, st, true));
    CHECK(st.side[0].wall.empty());
    CHECK(relaxedKeysOf(cut.carried / st.side[0].cur) == cut.end(0).made.at(0).keys);
  }
  CHECK(snapshot(cut.fullFolder) == cut.was);
  std::filesystem::remove_all(dir);

  // Two empty cells, levels of hundreds made in parts: the first level made
  // (the goal end's) comes back two levels below its cut for ten
  // arrangements, where the guard is forced to stand.
  {
    const GridBoard wide = wideHeartBoard(true, 3);
    const SavedCut deep = savedCut(wide, 6, 12, dir);
    REQUIRE(deep.oracle.emptyCells == 2);
    REQUIRE(deep.cuts == std::array<unsigned int, 2>{6, 6});
    REQUIRE(deep.end(1).edge < deep.end(0).edge);
    REQUIRE(deep.end(1).made.at(0).repeats.at(2).twoWay == 10);
    // (in parts the level ends at the first part that finds one: so many
    // or more)
    for (const unsigned int parts : {1U, 4U}) {
      INFO(parts << " parts");
      SlideSearch once = efficiencySearch(6, dir, true);
      once.parts = parts;
      once.thinWall = 2;
      once.meetingOnly = true;
      CHECK_FALSE(findSlidePath(wide.puz, wide.pr(), *wide.start, once).has_value());
      CHECK(once.outcome == SlideOutcome::Disk);
      CHECK(once.fromSavedRefused);
      CHECK_FALSE(once.saved);
      INFO(once.error);
      REQUIRE(once.wallRepeats.size() == 1);
      CHECK(once.wallRepeats[0].goalEnd);
      CHECK(once.wallRepeats[0].guard);
      const std::uint64_t held = once.wallRepeats[0].levels.at(0).twoWay +
                                 once.wallRepeats[0].levels.at(0).oneWay;
      if (parts == 1) {
        CHECK(held == 10);
      } else {
        CHECK(held >= 1);
        CHECK(held < 10);
      }
      CHECK(once.error.find(" found " + std::to_string(held) +
                            (parts == 1 ? " arrangements" : " or more arrangements") +
                            " of the first level it made at the goal end in level 4 of that "
                            "search and in no newer one") != std::string::npos);
      CHECK(foldersIn(dir) == std::set<std::string>{deep.fullFolder.filename().string()});
      CHECK(snapshot(deep.fullFolder) == deep.was);
    }
    // The guard counts what no newer level holds. With the guard a level
    // lower (the first level taken to come back three levels: the level
    // three below the cut), it holds stops of arrangements found again, each
    // of which the level above holds too: nothing is counted against it, and
    // the search goes on to the oracle's meeting.
    {
      SlideSearch once = efficiencySearch(6, dir, true);
      once.parts = 1;
      once.thinWall = 3;
      once.meetingOnly = true;
      CHECK_FALSE(findSlidePath(wide.puz, wide.pr(), *wide.start, once).has_value());
      CHECK(once.outcome == SlideOutcome::Met);
      CHECK_FALSE(once.fromSavedRefused);
      REQUIRE(deep.run().met.has_value());
      CHECK(once.depth == *deep.run().met);
      REQUIRE(once.wallRepeats.size() == 2);
      std::uint64_t held = 0;
      for (const SlideWallRepeats& found : once.wallRepeats) {
        CHECK(found.guard);
        REQUIRE(found.levels.size() == 2);
        CHECK(found.levels[1].level == 3);
        CHECK(found.levels[1].twoWay + found.levels[1].oneWay == 0);
        held += found.levels[1].inLevel;
      }
      CHECK(held > 0);
      CHECK(foldersIn(dir) == std::set<std::string>{deep.fullFolder.filename().string()});
      CHECK(snapshot(deep.fullFolder) == deep.was);
    }
    std::filesystem::remove_all(dir);
  }
}

// Stops inside a carried-on search's first levels (docs/SLIDE-RELAXED-
// SWITCH-PLAN.md, stage 4): a pause in the middle of the first level of
// each end leaves the search as it was, its wall with it, and carried on it
// makes the same levels to the same meeting; an abort there throws the
// carried-on search away and leaves the search that keeps every level, from
// which it is made again; a disk that fails at each of many points of the
// level's writing leaves the search saved at its last whole level. (A stop
// after the switch and before any level, and between any two levels, is
// what every stepped run of carriedOnAsOracle goes through.)
// The wall is never moved to an offload folder (docs/SLIDE-RELAXED-SWITCH-
// PLAN.md, stage 4; decision 0054 moves a window's older levels there when
// the disk is full): a carried-on search on disks too small for it moves
// its window's levels before the newest, which it then reads there, and
// keeps each end's wall in its own folder until the end's first level is
// whole. Every state it saves names its files where they are, the oracle's
// sets, and the ends meet as on a disk with room.
TEST_CASE("sliding: a carried-on search on a full disk moves its window's levels and never its "
          "wall",
          "[sliding][cells][window][carry][offload][resume][parallel]") {
  const ScratchDir scratch("slidecarried_offload");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = wideHeartBoard(true, 3);
  const SavedCut cut = savedCut(g, 6, 12, dir);
  const SlideCarriedRun& run = cut.run();
  REQUIRE(run.met.has_value());
  const auto mode = [&]() {
    SlideSearch s = efficiencySearch(6, dir, true);
    s.parts = 1;
    s.meetingOnly = true;
    s.memoryLevelBytes = 1;
    s.measureLevelBytes = 1;
    s.autosaveEveryLevel = true;
    return s;
  };
  // on a disk with room: what its files take at their most, and what they
  // take as the search is made (the window's levels and the walls)
  SlideSearch plain = mode();
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, plain).has_value());
  REQUIRE(plain.outcome == SlideOutcome::Met);
  CHECK(plain.offloadedFiles == 0);
  REQUIRE(plain.diskBytes > 0);
  CHECK(snapshot(cut.fullFolder) == cut.was);
  std::uint64_t made = 0;
  {
    SlideSearch only = mode();
    only.maxDepth = cut.cuts[0] + cut.cuts[1];
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, only).has_value());
    REQUIRE(only.outcome == SlideOutcome::Stopped);
    for (const auto& e : std::filesystem::directory_iterator(cut.carried)) {
      made += e.file_size();
    }
    std::filesystem::remove_all(cut.carried);
  }
  REQUIRE(made > 0);
  // disks a little larger than the search as it is made (short of room
  // from its first level on, while an end still has its wall), and of the
  // most it takes and more (short of room later)
  const std::vector<std::uint64_t> disks = {made + made / 20,
                                            made + made / 3,
                                            plain.diskBytes + plain.diskBytes / 5,
                                            plain.diskBytes + 2 * plain.diskBytes / 5,
                                            plain.diskBytes + 7 * plain.diskBytes / 10};

  int moved = 0;
  unsigned int movedFiles = 0;
  unsigned int wallsSeen = 0;
  // states that name a wall beside levels in the offload folder
  unsigned int wallBesideMoved = 0;
  for (const std::uint64_t disk : disks) {
    INFO("a disk of " << disk << " bytes (the search as it is made " << made
                      << ", at its most " << plain.diskBytes << ")");
    SlideSearch s = mode();
    s.offload.dir = off.string();
    s.offload.whenFull = true;
    s.offload.sameDiskOk = true;
    s.diskReserve = 0;
    s.pretendDiskBytes = disk;
    std::map<std::string, std::pair<int, unsigned int>> compared;
    unsigned int away = 0;
    s.onLog = [&](LogLevel, const std::string& line) {
      if (!line.starts_with("Saved the search's state in ")) {
        return;
      }
      (void)carriedStateAsOracle(cut.carried, run, 3, false, compared);
      CHECK(namedFilesThere(cut.carried));
      sliding::detail::SavedSearch st;
      REQUIRE(sliding::detail::readState(cut.carried, st, true));
      wallBesideMoved +=
          !st.offloadDirs.empty() && (!st.side[0].wall.empty() || !st.side[1].wall.empty()) ? 1 : 0;
      for (const sliding::detail::SavedSide& side : st.side) {
        away += side.prevAt != 0 ? 1 : 0;
        for (const std::uint32_t at : side.storedAt) {
          away += at != 0 ? 1 : 0;
        }
        // a wall's level: a file of the search's own folder, none of its
        // name in the offload folder
        for (const auto& [level, name] : side.wall) {
          wallsSeen++;
          CHECK(std::filesystem::is_regular_file(cut.carried / name));
          CHECK_FALSE(std::filesystem::exists(off / cut.carried.filename() / name));
        }
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(snapshot(cut.fullFolder) == cut.was);
    if (s.outcome == SlideOutcome::Met) {
      REQUIRE(s.meeting.has_value());
      CHECK(s.depth == *run.met);
      for (unsigned int piece = 0; piece < run.meetingPlaces.size(); piece++) {
        CHECK(s.meeting->board.getX(piece) == run.meetingPlaces[piece][0]);
        CHECK(s.meeting->board.getY(piece) == run.meetingPlaces[piece][1]);
      }
      moved += s.offloadedFiles > 0 ? 1 : 0;
      movedFiles += s.offloadedFiles;
      // levels named in the offload folder by a state, where any moved
      CHECK((away > 0) == (s.offloadedFiles > 0));
      // (the search is over: nothing of it in either place)
      CHECK_FALSE(std::filesystem::exists(cut.carried));
      CHECK(std::filesystem::is_empty(off));
    } else {
      // too small even so: stopped for the disk, saved as it stands
      CHECK(s.outcome == SlideOutcome::Disk);
      CHECK(s.saved);
      CHECK(namedFilesThere(cut.carried));
      sliding::detail::removeSearchFolder(cut.carried);
      CHECK(std::filesystem::is_empty(off));
    }
  }
  WARN("carried on full disks: " << moved << " searches moved " << movedFiles
                                 << " levels of their windows and met; walls told in "
                                 << wallsSeen << " states, " << wallBesideMoved
                                 << " of them beside levels in the offload folder");
  CHECK(moved >= 2);
  CHECK(wallsSeen >= 5);
  CHECK(wallBesideMoved >= 1);
  std::filesystem::remove_all(dir);
}

namespace {

// A board's search carried on from `depth` moves, cut short inside the
// first level of each end (carriedOnAsOracle's stopIn and failIn): by a
// pause, by an abort, and by a disk that fails at marks through the
// level's writing. How many ends made a first level that a state told.
int stoppedInFirstLevels(const char* name, const GridBoard& g, int grid, unsigned int depth,
                         const std::filesystem::path& dir, CarryTally& t) {
  INFO(name << ", saved " << depth << " moves deep");
  // the levels in the order they are made, and each end's first among them
  std::vector<int> order;
  REQUIRE(carriedOnAsOracleOf(g, grid, depth, CarryRun{}, dir, t, &order));
  int firsts = 0;
  for (int end = 0; end < 2; end++) {
    const auto at = std::ranges::find(order, end);
    if (at == order.end()) {
      continue;
    }
    firsts++;
    INFO("stopped in the first level of the " << (end == 0 ? "start" : "goal") << " end");
    CarryRun how;
    how.stopIn = static_cast<int>(at - order.begin());
    CHECK(carriedOnAsOracleOf(g, grid, depth, how, dir, t));
    how.stopKind = StopKind::Abort;
    CHECK(carriedOnAsOracleOf(g, grid, depth, how, dir, t));
    CarryRun failing;
    failing.failIn = how.stopIn;
    CHECK(carriedOnAsOracleOf(g, grid, depth, failing, dir, t));
  }
  return firsts;
}

}  // namespace

TEST_CASE("sliding: a carried-on search stopped inside its first levels is carried on to the "
          "same meeting",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_inside");
  const std::filesystem::path dir = scratch.path() / "work";
  CarryTally t;
  CHECK(stoppedInFirstLevels("walked cell board 4", walkedCellBoard(4, 8), 3, 7, dir, t) == 2);
  // (first levels that come back into their wall)
  CHECK(stoppedInFirstLevels("mini heart 1", miniHeartBoard(1, 4), 6, 6, dir, t) == 2);
  tellCarry(t);
  CHECK(t.stops == 8);
  CHECK(t.failures >= 8);
  CHECK(t.repeated >= 4);
  CHECK(t.outside == 0);
}

// The same with levels of hundreds of arrangements, each pass of a level
// its own share of them.
TEST_CASE("sliding: a carried-on search with larger levels stopped inside its first levels is "
          "carried on to the same meeting",
          "[sliding][cells][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidecarried_inside_more");
  const std::filesystem::path dir = scratch.path() / "work";
  CarryTally t;
  CHECK(stoppedInFirstLevels("wide heart with copies", wideHeartBoard(true, 3), 6, 12, dir, t) ==
        2);
  tellCarry(t);
  CHECK(t.stops == 4);
  CHECK(t.failures >= 20);
  CHECK(t.outside == 0);
}

namespace {

// What the folders of a saved search hold by now (SavedFull::now).
enum class FullNow : std::uint8_t {
  Whole,  // every file of it, and of its folders in offload folders, as it was
  Gone,   // no folder of it, in the work folder or in an offload folder
  Part,   // anything else: a file gone or changed, a folder left behind
};

// A saved search that keeps every level, as it is before a search made
// from it deletes it (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b): its
// folder and its folders in offload folders (as its state names them), with
// every file of them as it is.
struct SavedFull {
  std::filesystem::path folder;
  std::vector<std::filesystem::path> folders;
  std::vector<std::map<std::string, FileSnapshot>> was;

  [[nodiscard]] FullNow now() const {
    bool whole = true;
    bool gone = true;
    for (std::size_t k = 0; k < folders.size(); k++) {
      const bool there = std::filesystem::exists(folders[k]);
      gone = gone && !there;
      whole = whole && there && snapshot(folders[k]) == was[k];
    }
    return whole ? FullNow::Whole : gone ? FullNow::Gone : FullNow::Part;
  }
  // The bytes that deleting it frees: its files that have no other name (a
  // search with a window whose levels are links to its files holds some).
  [[nodiscard]] std::uint64_t freeable() const {
    std::uint64_t bytes = 0;
    for (const std::filesystem::path& f : folders) {
      for (const auto& e : std::filesystem::directory_iterator(f)) {
        bytes += e.hard_link_count() == 1 ? e.file_size() : 0;
      }
    }
    return bytes;
  }
};

// The folders of a saved search as they are now, by the state `named` (its
// own state.bin, or a copy of it kept where the test damages that one).
SavedFull savedFullAs(const std::filesystem::path& folder,
                      const sliding::detail::SavedSearch& named) {
  SavedFull out;
  out.folder = folder;
  out.folders.push_back(folder);
  for (const std::string& d : named.offloadDirs) {
    out.folders.emplace_back(d);
  }
  for (const std::filesystem::path& f : out.folders) {
    out.was.push_back(snapshot(f));
  }
  return out;
}

SavedFull savedFullIn(const std::filesystem::path& folder) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  return savedFullAs(folder, st);
}

// Whether a state that names the saved search its search was made from as
// still to be deleted says that the search no longer needs it: each end is
// deeper than that saved search was there and has no wall left; or, of a
// meeting's state, which holds it for a path refused, the deletion is begun
// (the bytes it frees are in the state: the path is whole, or a half
// stopped for the disk).
bool noLongerNeeds(const sliding::detail::SavedSearch& st) {
  if (st.met) {
    return st.source.bytes != 0;
  }
  for (int i = 0; i < 2; i++) {
    if (st.side[i].depth <= st.source.depth[i] || !st.side[i].wall.empty()) {
      return false;
    }
  }
  return true;
}

// Watches a search made from a saved search (`full`) through every line it
// logs, as a run killed at that line would leave the disk: the saved search
// against what the state of the search made (in `carried`) says on the disk
// at that moment.
//  - No state there (the switch under way, or the search over): as it was,
//    unless it was deleted before.
//  - A state that names it as still to delete and still needs it: whole,
//    every file as it was.
//  - A state that names it and no longer needs it: whole (the deletion not
//    begun) or gone (deleted, the state still to say so); never in part at a
//    line the search tells.
//  - A state that names none: gone.
// And once gone it stays gone. `wrong` holds the lines at which that did
// not hold.
struct FreeWatch {
  const SavedFull* full = nullptr;
  std::filesystem::path carried;
  // the lines told in each of those states
  int unsaved = 0;
  int needed = 0;
  int due = 0;
  int deleted = 0;
  int done = 0;
  std::vector<std::string> wrong;
  // the state on the disk as the saved search was first seen gone, and what
  // deleting it would free as it was last seen whole and no longer needed
  std::optional<sliding::detail::SavedSearch> goneAt;
  std::uint64_t freeable = 0;
  bool wasGone = false;
  SlideLog log;

  FreeWatch(const SavedFull& of, std::filesystem::path folder)
      : full(&of), carried(std::move(folder)), wasGone(of.now() == FullNow::Gone) {}

  void line(const std::string& text) {
    const FullNow now = full->now();
    sliding::detail::SavedSearch st;
    const bool saved = sliding::detail::readState(carried, st, true);
    bool ok = now != FullNow::Part && (now == FullNow::Gone || !wasGone);
    if (!saved) {
      unsaved++;
      ok = ok && (now == FullNow::Gone) == wasGone;
    } else if (st.source.toFree && !noLongerNeeds(st)) {
      needed++;
      ok = ok && now == FullNow::Whole;
    } else if (st.source.toFree) {
      (now == FullNow::Whole ? due : deleted)++;
      if (now == FullNow::Whole) {
        freeable = full->freeable();
      }
    } else {
      done++;
      ok = ok && now == FullNow::Gone;
    }
    if (now == FullNow::Gone && !wasGone) {
      wasGone = true;
      if (saved) {
        goneAt = st;
      }
    }
    if (!ok) {
      wrong.push_back(text.substr(0, 160));
    }
  }
  // (`also`: called with each line after it is looked at)
  void watch(SlideSearch& s, std::function<void(const std::string&)> also = nullptr) {
    s.onLog = [this, also = std::move(also)](LogLevel, const std::string& text) {
      {
        const std::lock_guard<std::mutex> lock(log.m);
        log.lines.push_back(text);
      }
      line(text);
      if (also) {
        also(text);
      }
    };
  }
  [[nodiscard]] std::string firstWrong() const { return wrong.empty() ? "" : wrong.front(); }
  // Where a line that holds `text` was told, among the lines; -1 for none.
  [[nodiscard]] std::ptrdiff_t at(const std::string& text) {
    const std::lock_guard<std::mutex> lock(log.m);
    const auto it = std::ranges::find_if(log.lines, [&](const std::string& line) {
      return line.find(text) != std::string::npos;
    });
    return it == log.lines.end() ? -1 : it - log.lines.begin();
  }
};

// The lines a search made from a saved search tells of it as it deletes it.
const std::string kNoLongerNeeds = " no longer needs the saved search in ";
const std::string kBegins = " bytes in files of its own: its deletion begins.";
const std::string kIsDeleted = ", which kept every level, is deleted (";
const std::string kFirstLevel = " end made after it was carried on from ";
const std::string kTwoHalves = "The path is made of two halves";

// The board's saved search that keeps every level, `depth` moves deep (0: a
// move short of the board's fewest), in `dir` (emptied first): its folder.
// With `nas`, its levels older than a window of three moved to its folder
// there, the state naming them there as the search does when it moves them
// (decision 0050; by hand, so that which are there does not hang on the
// mover's pace).
std::filesystem::path fullSavedAt(const GridBoard& g, int grid, unsigned int depth,
                                  const std::filesystem::path& dir,
                                  const std::filesystem::path& nas = {}, bool ranked = false) {
  std::filesystem::remove_all(dir);
  if (depth == 0) {
    SlideSearch memory = nestedSearch(grid);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, memory);
    REQUIRE(path.has_value());
    REQUIRE(path->getMoves() >= 2);
    depth = path->getMoves() - 1;
  }
  SlideSearch full = nestedSearch(grid);
  // (in ranked keys: what a solve without Efficiency mode saves by default,
  // carried on in one pass a level)
  full.ranked = ranked;
  full.workDir = dir.string();
  full.maxDepth = depth;
  full.threads = 2;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
  REQUIRE(full.outcome == SlideOutcome::Stopped);
  REQUIRE(full.saved);
  REQUIRE(full.rankedKeys == ranked);
  const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, full).folder;
  REQUIRE(stateMagic(folder) == "BTSLSV02");
  if (!nas.empty()) {
    const std::filesystem::path away = std::filesystem::absolute(nas / folder.filename());
    std::filesystem::remove_all(nas);
    std::filesystem::create_directories(away);
    sliding::detail::SavedSearch f;
    REQUIRE(sliding::detail::readState(folder, f, true));
    f.offloadDirs = {away.string()};
    int moved = 0;
    for (sliding::detail::SavedSide& side : f.side) {
      side.storedAt.assign(side.stored.size(), 0);
      for (std::size_t k = 0; k < side.stored.size(); k++) {
        if (side.stored[k].first + 3 <= side.depth) {
          std::filesystem::rename(folder / side.stored[k].second, away / side.stored[k].second);
          side.storedAt[k] = 1;
          moved++;
        }
      }
    }
    REQUIRE(moved >= 2);
    REQUIRE(sliding::detail::writeState(folder, f));
    REQUIRE(stateMagic(folder) == "BTSLSV05");
  }
  return folder;
}

// What a search made from a saved search came to, run to its end as the
// programs run it (freedAtItsPoint).
struct FreedRun {
  // how deep each end of the saved search was, and the levels each end of
  // the search made from it had made when the saved search was deleted
  // (`atMeeting`: its two ends had met, and the meeting was its state)
  std::array<unsigned int, 2> cuts{};
  std::array<unsigned int, 2> made{};
  bool atMeeting = false;
  // (and then: only once the halves of the path were made, the lines told
  // before with the meeting's state naming it and the saved search whole)
  bool afterHalves = false;
  std::uint64_t bytes = 0;
};

// The saved search in `fullFolder` (of the work folder `dir`; its folders
// in offload folders under `nas`) carried on by the search of `mode`
// (windowFromSaved; given whether to keep the saved search), to its meeting
// alone or with `toPath` to its path, twice: kept (SlideSettings::
// keepSaved), then as the programs run it, the saved search deleted by the
// search made from it once that no longer needs it.
//  - The two runs are the same search: the same levels, level for level,
//    the same meeting and path, as many arrangements visited; the kept run
//    leaves the saved search as it was.
//  - At every line the second run logs, the saved search is what the state
//    on the disk asks for (FreeWatch): whole until that state says the
//    search no longer needs it, gone once the state names none.
//  - It is deleted at the first state in which each end has made a level
//    since (the end that made its first level last has made that one
//    alone): no earlier (the lines before were told with it whole) and no
//    later (the same save). Where the ends met before that, with the
//    meeting's state on the disk and the halves of the path made: through
//    every line of the halves it is whole.
//  - Its folders in offload folders go with it, and the bytes told are the
//    bytes its files took: all of them, or with `linked` (a window whose
//    levels are links to its files) those the search made holds no link to
//    as it deletes it.
FreedRun freedRun(const GridBoard& g, const std::filesystem::path& fullFolder,
                  const std::filesystem::path& dir, const std::filesystem::path& nas, bool toPath,
                  bool linked, const std::function<SlideSearch(bool)>& mode) {
  const SavedFull full = savedFullIn(fullFolder);
  const bool offload = full.folders.size() > 1;
  const std::uint64_t bytes = full.freeable();
  FreedRun out;
  {
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(fullFolder, st, true));
    out.cuts = {st.side[0].depth, st.side[1].depth};
  }
  INFO("the saved search " << out.cuts[0] << " + " << out.cuts[1] << " moves deep"
                           << (offload ? ", its older levels in an offload folder" : "")
                           << (toPath ? ", to the path" : ", to the meeting"));
  const std::filesystem::path carried = dir / searchName(g.puz, g.pr(), *g.start, mode(true)).folder;

  // kept: the search to compare with
  SlideSearch kept = mode(true);
  LevelSizes keptLevels;
  keptLevels.watch(kept);
  const std::optional<Separation> keptPath = findSlidePath(g.puz, g.pr(), *g.start, kept);
  CHECK(keptPath.has_value() == toPath);
  CHECK_FALSE(kept.freed.has_value());
  CHECK(full.now() == FullNow::Whole);
  CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});

  // as the programs run it
  SlideSearch s = mode(false);
  LevelSizes levels;
  levels.watch(s);
  FreeWatch watch(full, carried);
  watch.watch(s);
  std::vector<SlideFreed> told;
  s.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
  INFO("the first line told with the saved search not as the state asks: " << watch.firstWrong());
  CHECK(watch.wrong.empty());
  // the same search
  CHECK(s.outcome == kept.outcome);
  CHECK(levels.lines == keptLevels.lines);
  CHECK(s.visited == kept.visited);
  CHECK(s.depth == kept.depth);
  CHECK(s.carriedFrom == kept.carriedFrom);
  CHECK(s.wallRepeats.size() == kept.wallRepeats.size());
  REQUIRE(s.meeting.has_value() == kept.meeting.has_value());
  if (s.meeting) {
    CHECK(s.meeting->fromStart == kept.meeting->fromStart);
    CHECK(s.meeting->fromGoal == kept.meeting->fromGoal);
  }
  REQUIRE(path.has_value() == keptPath.has_value());
  if (path) {
    CHECK(placesAlong(*path) == placesAlong(*keptPath));
    checkGridPath(g, *path);
  }
  // deleted: the folder and its folder in the offload folder, the bytes
  CHECK(full.now() == FullNow::Gone);
  CHECK(std::filesystem::is_empty(dir));
  if (offload) {
    CHECK(std::filesystem::is_empty(nas));
  }
  REQUIRE(s.freed.has_value());
  CHECK(s.freed->deleted);
  CHECK(s.freed->why.empty());
  CHECK(s.freed->folder == fullFolder.string());
  CHECK(s.freed->bytes == watch.freeable);
  if (linked) {
    // (the levels the search made still holds are not freed)
    CHECK(watch.freeable < bytes);
    CHECK(watch.freeable > 0);
  } else {
    CHECK(watch.freeable == bytes);
  }
  REQUIRE(told.size() == 1);
  CHECK(told[0].folder == s.freed->folder);
  CHECK(told[0].bytes == s.freed->bytes);
  CHECK(told[0].deleted);
  out.bytes = s.freed->bytes;
  // at its point: told needed while it was, then no longer needed with it
  // whole (the save on the disk), then deleted
  CHECK(watch.needed >= 1);
  CHECK(watch.due >= 1);
  CHECK(watch.deleted >= 1);
  CHECK(watch.at(kNoLongerNeeds + fullFolder.string()) >= 0);
  CHECK(watch.at(kNoLongerNeeds) < watch.at(kIsDeleted));
  CHECK(watch.log.says("The saved search in " + fullFolder.string() + kIsDeleted));
  REQUIRE(watch.goneAt.has_value());
  const sliding::detail::SavedSearch& at = *watch.goneAt;
  CHECK(at.source.toFree);
  // (the bytes it frees were in the state before anything of it went)
  CHECK(at.source.bytes == out.bytes);
  out.atMeeting = at.met;
  out.afterHalves = watch.at(kTwoHalves) >= 0 && watch.at(kTwoHalves) < watch.at(kNoLongerNeeds) &&
                    watch.at(kTwoHalves) < watch.at(kBegins);
  CHECK(watch.at(kNoLongerNeeds) < watch.at(kBegins));
  CHECK(watch.at(kBegins) < watch.at(kIsDeleted));
  if (!at.met) {
    for (std::size_t i = 0; i < 2; i++) {
      REQUIRE(at.side[i].depth > out.cuts.at(i));
      CHECK(at.side[i].wall.empty());
      out.made.at(i) = at.side[i].depth - out.cuts.at(i);
    }
    // the first such state: the end that made its first level last has
    // made no other
    CHECK(std::min(out.made[0], out.made[1]) == 1);
  }
  std::filesystem::remove_all(dir);
  std::filesystem::remove_all(nas);
  return out;
}

// freedRun of the board's saved search `depth` moves deep (fullSavedAt; 0:
// a move short of its fewest; with `offload` its older levels in an offload
// folder), carried on in Efficiency mode as the relaxed puzzle's.
FreedRun freedAtItsPoint(const GridBoard& g, int grid, unsigned int depth, bool toPath,
                         bool offload, const std::filesystem::path& scratch,
                         bool ranked = false) {
  const std::filesystem::path dir = scratch / "work";
  const std::filesystem::path nas = scratch / "nas";
  const std::filesystem::path fullFolder =
      fullSavedAt(g, grid, depth, dir, offload ? nas : std::filesystem::path(), ranked);
  return freedRun(g, fullFolder, dir, nas, toPath, false, [&](bool keep) {
    SlideSearch s = efficiencySearch(grid, dir, true);
    s.keepSaved = keep;
    s.meetingOnly = !toPath;
    return s;
  });
}

}  // namespace

namespace {

// The board's own search of `g` with a window of 3 levels in ranked keys (or
// with `ranked` false in the keys of before), saved `depth` moves deep in
// `dir`: what newest moves only saves, named without the relaxed puzzle.
// Its folder.
std::filesystem::path windowSavedAt(const GridBoard& g, int grid, unsigned int depth,
                                    const std::filesystem::path& dir, bool ranked = true) {
  SlideSearch w = nestedSearch(grid);
  w.ranked = ranked;
  w.window = kSlideEfficiencyWindow;
  w.workDir = dir.string();
  w.maxDepth = depth;
  w.threads = 2;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, w).has_value());
  REQUIRE(w.outcome == SlideOutcome::Stopped);
  REQUIRE(w.saved);
  REQUIRE(w.rankedKeys == ranked);
  const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, w).folder;
  REQUIRE(stateMagic(folder) == "BTSLSV03");
  return folder;
}

// The later relaxed switch's search (SlideSettings::relaxedFromWindow), as a
// run of Efficiency mode's Continue with the type changed to Relaxed makes
// it, to `maxDepth` moves (0: no limit), the saved search kept.
SlideSearch fromWindowSearch(int grid, const std::filesystem::path& dir, unsigned int maxDepth) {
  SlideSearch s = efficiencySearch(grid, dir, true);
  s.relaxedFromWindow = true;
  s.maxDepth = maxDepth;
  return s;
}

}  // namespace

// The later relaxed switch from a search with a window of 3 levels
// (SlideSettings::relaxedFromWindow) as it is made, stopped, killed and
// refused, on a board of two empty cells with no path, saved 16 moves deep:
//  - made: its state BTSLSV08, each end's cut its depth, the window's three
//    levels and no wall, the counts carried on; the log says what it took;
//  - refused with nothing written where the disk has no room for the levels
//    as they are (written in one pass);
//  - a pause or an abort before each level is written again, and once all
//    are: the search with the window as it was (names, bytes, times), no
//    folder of the relaxed search, none half made; the switch made again
//    is the same folder;
//  - a disk that fails at marks further and further into what it writes;
//  - a folder left half made by a run that was killed goes first;
//  - the search with the window deleted once each end has made a level
//    (keepSaved off): named in the state with its window from the switch
//    on, and deleted as a run killed between the save and the deletion is
//    taken up; one carried on since is kept, and the record dropped;
//  - without relaxedFromWindow it is carried on as it is (stage 3).
TEST_CASE("sliding: a search with a window carried on as the relaxed puzzle's is stopped, killed or "
          "refused and made again",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefromwindow_stops");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = cellBoard(14, true);
  // (its search ends 25 moves deep: from 16 each end has levels to make
  // before the search with the window is deleted)
  const unsigned int depth = 16;
  const std::filesystem::path windowFolder = windowSavedAt(g, 3, depth, dir);
  const std::filesystem::path carried =
      dir / searchName(g.puz, g.pr(), *g.start, efficiencySearch(3, dir, false)).folder;
  REQUIRE(carried != windowFolder);
  std::filesystem::path making = carried;
  making += ".making";
  sliding::detail::SavedSearch ws;
  REQUIRE(sliding::detail::readState(windowFolder, ws, true));
  REQUIRE(ws.window == kSlideEfficiencyWindow);
  const std::map<std::string, FileSnapshot> was = snapshot(windowFolder);
  const std::string written = " is written again in the relaxed puzzle's keys in one pass: ";
  const auto untouched = [&] {
    CHECK(foldersIn(dir) == std::set<std::string>{windowFolder.filename().string()});
    CHECK(snapshot(windowFolder) == was);
  };
  const auto switched = [&] { return fromWindowSearch(3, dir, depth); };

  // the switch never disturbed: what every other must come to
  {
    SlideSearch made = switched();
    SlideLog log;
    log.watch(made);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    REQUIRE(made.convertedFrom == windowFolder.string());
    CHECK(made.convertedWindow == kSlideEfficiencyWindow);
    CHECK(made.relaxedSearch);
    CHECK(made.carriedFrom == std::array<unsigned int, 2>{ws.side[0].depth, ws.side[1].depth});
    CHECK(made.visited == ws.visited);
    CHECK(log.says("The saved search in " + windowFolder.string() +
                   ", which keeps only its newest 3 levels at each end and tells every stop apart "
                   "(the start end " +
                   std::to_string(ws.side[0].depth) + " moves deep, the goal end " +
                   std::to_string(ws.side[1].depth) +
                   "), is carried on as the relaxed puzzle's search with a window of 3 levels in " +
                   carried.string() + ", from move " + std::to_string(depth) +
                   ": its window's levels (6 files), which the first level made at each end is "
                   "looked up in, with no wall below them (5 levels are what that level can come back to; on a board of 2 empty cells no "
                   "first level has been found to come back below the window's), "));
    CHECK(log.says(". The saved search with a window of levels is left as it was."));
  }
  {
    // its state: each end's cut its depth, the window's three levels, no
    // wall, the counts of the search with the window carried on, nothing to
    // delete (kept, as asked)
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    CHECK(stateMagic(carried) == "BTSLSV08");
    CHECK(st.window == kSlideEfficiencyWindow);
    CHECK(st.visited == ws.visited);
    CHECK(st.carriedVisited == ws.visited);
    CHECK(st.oneWayRepeats == ws.oneWayRepeats);
    CHECK(st.windowEdgeRepeats == ws.windowEdgeRepeats);
    CHECK_FALSE(st.source.toFree);
    for (int i = 0; i < 2; i++) {
      INFO((i == 0 ? "the start end" : "the goal end"));
      const sliding::detail::SavedSide& side = st.side[i];
      CHECK(side.depth == ws.side[i].depth);
      CHECK(side.carriedFrom == ws.side[i].depth);
      CHECK(side.wall.empty());
      REQUIRE(side.stored.size() == 1);
      CHECK(side.stored[0].first + 2 == side.depth);
    }
  }
  const RelaxedFolder whole = relaxedFolder(carried);
  const std::size_t levels = whole.levels.size();
  // (each end its window's three levels, no wall)
  REQUIRE(levels == 6);
  CHECK(snapshot(windowFolder) == was);
  std::filesystem::remove_all(carried);
  const auto again = [&] {
    SlideSearch made = switched();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == windowFolder.string());
    CHECK_FALSE(std::filesystem::exists(making));
    CHECK(relaxedFolder(carried) == whole);
    CHECK(snapshot(windowFolder) == was);
    std::filesystem::remove_all(carried);
  };

  // no room: refused with what it lacks (the levels as they are: one pass),
  // and nothing written
  {
    std::uint64_t bytes = 0;
    for (const auto& [name, keys] : whole.levels) {
      bytes += std::filesystem::file_size(windowFolder / name);
    }
    SlideSearch tight = switched();
    tight.diskBudget = 1;
    SlideLog log;
    log.watch(tight);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, tight).has_value());
    CHECK(tight.outcome == SlideOutcome::Disk);
    CHECK(tight.fromSavedRefused);
    CHECK(tight.savedUnread);
    CHECK(tight.convertedFrom.empty());
    INFO(tight.error);
    CHECK(tight.error.starts_with("The saved search could not be carried on as the relaxed "
                                  "puzzle's search: its newest levels, " +
                                  sliding::bytesText(bytes) +
                                  ", have to be written again in the relaxed puzzle's keys, which "
                                  "takes up to " +
                                  sliding::bytesText(bytes) + " on the disk, "));
    CHECK(tight.error.ends_with(". It is kept as it is."));
    CHECK_FALSE(log.says(written));
    untouched();
  }

  // a stop before each level is written again, a pause as an abort
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    for (std::size_t before = 0; before < levels; before++) {
      INFO((kind == StopKind::Pause ? "a pause" : "an abort") << " once " << before
                                                              << " levels are written");
      const StopSource stop;
      SlideSearch made = switched();
      made.stop = stop.token();
      std::size_t told = 0;
      bool searching = false;
      bool stoppedSaid = false;
      made.onLog = [&](LogLevel, const std::string& line) {
        if (line.find(written) != std::string::npos && ++told == before) {
          stop.request(kind);
        }
        stoppedSaid = stoppedSaid ||
                      (line.starts_with(kind == StopKind::Pause
                                            ? "The search stopped while the levels"
                                            : "The search was aborted while the levels") &&
                       line.ends_with("nothing of that is kept, and the saved search is left as "
                                      "it was."));
      };
      made.onDepth = [&](std::uint64_t) { searching = true; };
      if (before == 0) {
        stop.request(kind);
      }
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
      CHECK(made.outcome == SlideOutcome::Stopped);
      CHECK(made.saved == (kind == StopKind::Pause));
      CHECK_FALSE(made.resumed);
      CHECK_FALSE(made.fromSavedRefused);
      CHECK(made.convertedFrom.empty());
      CHECK_FALSE(searching);
      CHECK(told == before);
      CHECK(stoppedSaid);
      untouched();
    }
  }
  again();

  // a stop once the last level is written: the search is made. A pause
  // keeps it, an abort throws it away; the search with the window stays
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    INFO((kind == StopKind::Pause ? "a pause" : "an abort") << " once every level is written");
    const StopSource stop;
    SlideSearch made = fromWindowSearch(3, dir, 0);
    made.stop = stop.token();
    std::size_t told = 0;
    made.onLog = [&](LogLevel, const std::string& line) {
      if (line.find(written) != std::string::npos && ++told == levels) {
        stop.request(kind);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Stopped);
    CHECK(made.convertedFrom == windowFolder.string());
    CHECK(made.saved == (kind == StopKind::Pause));
    CHECK_FALSE(std::filesystem::exists(making));
    if (kind == StopKind::Pause) {
      CHECK(relaxedFolder(carried) == whole);
      std::filesystem::remove_all(carried);
    }
    untouched();
  }

  // a disk that fails: at marks further and further into what the switch
  // writes, until it is through
  {
    int failures = 0;
    bool through = false;
    for (std::uint64_t mark = 1; !through && mark < (std::uint64_t{1} << 40);
         mark += mark / 2 + 1) {
      INFO("the disk fails after " << mark << " bytes");
      SlideSearch made = switched();
      made.failWriteAt = mark;
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, made).has_value());
      if (made.outcome == SlideOutcome::Stopped) {
        through = true;
        CHECK(made.convertedFrom == windowFolder.string());
        CHECK(relaxedFolder(carried) == whole);
        std::filesystem::remove_all(carried);
        break;
      }
      failures++;
      CHECK(made.outcome == SlideOutcome::Disk);
      CHECK(made.fromSavedRefused);
      CHECK(made.savedUnread);
      CHECK(made.convertedFrom.empty());
      INFO(made.error);
      CHECK(made.error.starts_with("The saved search could not be carried on as the relaxed "
                                   "puzzle's search: "));
      CHECK(made.error.find(" could not be written again in " + carried.string() + ": ") !=
            std::string::npos);
      untouched();
    }
    CHECK(through);
    CHECK(failures >= 3);
  }
  again();

  // a folder left half made by a run that was killed goes first
  {
    std::filesystem::create_directories(making);
    std::ofstream(making / "000001.keys") << "left";
    std::ofstream(making / "state.bin") << "BTSLSV08";
    again();
  }

  // without relaxedFromWindow the search with the window is carried on as it
  // is (named without the relaxed puzzle: stage 3's carry), and nothing is
  // made of it
  {
    SlideSearch plain = efficiencySearch(3, dir, true);
    plain.maxDepth = depth + 1;
    SlideLog log;
    log.watch(plain);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, plain).has_value());
    CHECK(plain.resumed);
    CHECK_FALSE(plain.relaxedSearch);
    CHECK(plain.convertedFrom.empty());
    CHECK(log.says("not as the relaxed puzzle's: it is carried on as it is."));
    CHECK(foldersIn(dir) == std::set<std::string>{windowFolder.filename().string()});
  }

  // Deleted once each end has made a level: named in the state from the
  // switch on (a window of 3: SavedSource::window), and deleted at the save
  // after which each end has made one, the line saying so. On the deep cell
  // board (one empty cell) saved 3 + 3 moves deep, where the ends make their
  // first levels one after the other: on the board above the goal end makes
  // every level from there until the search finds no path.
  std::filesystem::remove_all(dir);
  const GridBoard deep = deepCellBoard(10);
  const unsigned int cut = 6;
  const std::filesystem::path deepWindow = windowSavedAt(deep, 3, cut, dir);
  const std::filesystem::path deepCarried =
      dir / searchName(deep.puz, deep.pr(), *deep.start, efficiencySearch(3, dir, false)).folder;
  sliding::detail::SavedSearch dws;
  REQUIRE(sliding::detail::readState(deepWindow, dws, true));
  const std::map<std::string, FileSnapshot> deepWas = snapshot(deepWindow);
  const std::filesystem::path aside = scratch.path() / "aside";
  std::filesystem::copy(deepWindow, aside, std::filesystem::copy_options::recursive);
  sliding::detail::SavedSource recorded;
  {
    SlideSearch made = fromWindowSearch(3, dir, cut);
    made.keepSaved = false;
    CHECK_FALSE(findSlidePath(deep.puz, deep.pr(), *deep.start, made).has_value());
    REQUIRE(made.outcome == SlideOutcome::Stopped);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(deepCarried, st, true));
    CHECK(stateMagic(deepCarried) == "BTSLSV08");
    recorded = st.source;
    CHECK(recorded.toFree);
    CHECK(recorded.searchKey == dws.searchKey);
    CHECK(recorded.depth[0] == dws.side[0].depth);
    CHECK(recorded.depth[1] == dws.side[1].depth);
    CHECK(recorded.visited == dws.visited);
    CHECK(recorded.window == kSlideEfficiencyWindow);
    CHECK(recorded.bytes == 0);
    CHECK(snapshot(deepWindow) == deepWas);
  }
  unsigned int deletedAt = 0;
  for (unsigned int k = 1; k <= 12 && deletedAt == 0; k++) {
    INFO("carried on to " << cut + k << " moves");
    SlideSearch made = fromWindowSearch(3, dir, cut + k);
    made.keepSaved = false;
    SlideLog log;
    log.watch(made);
    CHECK_FALSE(findSlidePath(deep.puz, deep.pr(), *deep.start, made).has_value());
    if (made.outcome != SlideOutcome::Stopped) {
      break;
    }
    if (made.freed.has_value()) {
      deletedAt = cut + k;
      CHECK(made.freed->deleted);
      CHECK(made.freed->bytes > 0);
      CHECK_FALSE(std::filesystem::exists(deepWindow));
      CHECK(log.says(" no longer needs the saved search in " + deepWindow.string()));
      CHECK(log.says("The saved search in " + deepWindow.string() +
                     ", which kept only its newest 3 levels at each end, is deleted ("));
      CHECK(made.freed->window == kSlideEfficiencyWindow);
      sliding::detail::SavedSearch st;
      REQUIRE(sliding::detail::readState(deepCarried, st, true));
      CHECK_FALSE(st.source.toFree);
      CHECK(st.side[0].depth > dws.side[0].depth);
      CHECK(st.side[1].depth > dws.side[1].depth);
    } else {
      CHECK(snapshot(deepWindow) == deepWas);
    }
  }
  REQUIRE(deletedAt != 0);
  // killed between that save and the deletion: the state names it still,
  // and the search with the window is there; it goes as the search is
  // taken up, before anything is searched
  const auto killedBefore = [&] {
    std::filesystem::remove_all(deepWindow);
    std::filesystem::copy(aside, deepWindow, std::filesystem::copy_options::recursive);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(deepCarried, st, true));
    st.source = recorded;
    REQUIRE(sliding::detail::writeState(deepCarried, st));
  };
  {
    killedBefore();
    SlideSearch made = fromWindowSearch(3, dir, deletedAt);
    made.keepSaved = false;
    CHECK_FALSE(findSlidePath(deep.puz, deep.pr(), *deep.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Stopped);
    REQUIRE(made.freed.has_value());
    CHECK(made.freed->deleted);
    CHECK_FALSE(std::filesystem::exists(deepWindow));
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(deepCarried, st, true));
    CHECK_FALSE(st.source.toFree);
  }
  {
    // carried on since (another count): kept, with why, and the record dropped
    killedBefore();
    sliding::detail::SavedSearch since = dws;
    since.visited++;
    REQUIRE(sliding::detail::writeState(deepWindow, since));
    const std::map<std::string, FileSnapshot> moved = snapshot(deepWindow);
    SlideSearch made = fromWindowSearch(3, dir, deletedAt);
    made.keepSaved = false;
    SlideLog log;
    log.watch(made);
    CHECK_FALSE(findSlidePath(deep.puz, deep.pr(), *deep.start, made).has_value());
    CHECK(made.outcome == SlideOutcome::Stopped);
    REQUIRE(made.freed.has_value());
    CHECK_FALSE(made.freed->deleted);
    CHECK(made.freed->why.find("it was carried on since") != std::string::npos);
    CHECK(snapshot(deepWindow) == moved);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(deepCarried, st, true));
    CHECK_FALSE(st.source.toFree);
  }
  {
    // another window there now: kept, with why
    killedBefore();
    sliding::detail::SavedSearch other = dws;
    other.window = 4;
    REQUIRE(sliding::detail::writeState(deepWindow, other));
    SlideSearch made = fromWindowSearch(3, dir, deletedAt);
    made.keepSaved = false;
    CHECK_FALSE(findSlidePath(deep.puz, deep.pr(), *deep.start, made).has_value());
    REQUIRE(made.freed.has_value());
    CHECK_FALSE(made.freed->deleted);
    CHECK(made.freed->why.find("keeps a window of 4 levels, not the window of 3 the search was "
                               "made from") != std::string::npos);
    CHECK(std::filesystem::exists(deepWindow / "state.bin"));
  }

  std::filesystem::remove_all(dir);
}

// The later relaxed switch refused (SlideSettings::relaxedFromWindow): on a
// board of three empty cells (turningHeartBoard, where a move takes three to
// undo and a window of three levels misses a repeat), with why and nothing
// read, written or changed, the advice before it (slideCarryPlan) saying
// the same; the search with the window is carried on as it is without the
// option. From a search whose ends have met: its path is what is left. And
// convertToWindow's plan from a search with a window refuses what is not
// one: a search that keeps every level, one carried on as the relaxed
// puzzle's already.
TEST_CASE("sliding: the later relaxed switch is refused on a board of three empty cells and from "
          "a search whose ends met",
          "[sliding][cells][window][carry][resume]") {
  const ScratchDir scratch("slidefromwindow_refused");
  const std::filesystem::path dir = scratch.path() / "work";
  {
    INFO("the turning heart board (three empty cells)");
    const GridBoard g = turningHeartBoard();
    const std::filesystem::path windowFolder = windowSavedAt(g, 3, 6, dir);
    const std::map<std::string, FileSnapshot> was = snapshot(windowFolder);
    const std::string why = "The saved search in " + windowFolder.string() +
                            " keeps only its newest 3 levels at each end, and the board has 3 "
                            "empty cells: carried on as the relaxed puzzle's search, the first "
                            "level made at each end would be looked up in those levels alone, "
                            "where it can come back to 6, and on a board of more than 2 empty "
                            "cells the levels a search with a window keeps have not been found "
                            "to be enough. It is kept as it is: carry it on as it is, or solve "
                            "the relaxed puzzle from the first move.";
    SlideSearch s = fromWindowSearch(3, dir, 0);
    SlideLog log;
    log.watch(s);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK(s.fromSavedRefused);
    CHECK(s.savedUnread);
    CHECK_FALSE(s.resumed);
    CHECK(s.convertedFrom.empty());
    CHECK(s.error == why);
    CHECK_FALSE(log.says(" is written again in the relaxed puzzle's keys"));
    CHECK(foldersIn(dir) == std::set<std::string>{windowFolder.filename().string()});
    CHECK(snapshot(windowFolder) == was);
    // what Continue is told before it: the same, nothing to make
    SlideSearch asked = fromWindowSearch(3, dir, 0);
    asked.resume = true;
    const SlideCarryPlan plan = slideCarryPlan(g.puz, g.pr(), *g.start, asked);
    CHECK(plan.carryOn == SlideCarryOn::None);
    CHECK(plan.why == why);
    // without the option: carried on as it is
    SlideSearch plain = efficiencySearch(3, dir, true);
    plain.maxDepth = 7;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, plain).has_value());
    CHECK(plain.resumed);
    CHECK_FALSE(plain.relaxedSearch);
    CHECK(foldersIn(dir) == std::set<std::string>{windowFolder.filename().string()});
    std::filesystem::remove_all(dir);
  }
  {
    INFO("a search whose ends have met");
    const GridBoard g = cellBoard(14, true);
    const std::filesystem::path windowFolder = windowSavedAt(g, 3, 10, dir);
    sliding::detail::SavedSearch met;
    REQUIRE(sliding::detail::readState(windowFolder, met, true));
    met.met = true;
    met.side[0].depth = 5;
    met.side[1].depth = 5;
    met.meeting.places.resize(2);
    met.alike = {0, 1};
    REQUIRE(sliding::detail::writeState(windowFolder, met));
    REQUIRE(stateMagic(windowFolder) == "BTSLSV06");
    const std::map<std::string, FileSnapshot> was = snapshot(windowFolder);
    SlideSearch s = fromWindowSearch(3, dir, 0);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK(s.fromSavedRefused);
    INFO(s.error);
    CHECK(s.error == "The saved search could not be carried on as the relaxed puzzle's search: the "
                     "saved search in " +
                         windowFolder.string() +
                         " has met its two ends: there is nothing left to carry on. It is kept "
                         "as it is.");
    CHECK(foldersIn(dir) == std::set<std::string>{windowFolder.filename().string()});
    CHECK(snapshot(windowFolder) == was);
    std::filesystem::remove_all(dir);
  }
  {
    // planWindow from a search with a window: not one that keeps every level,
    // nor one carried on as the relaxed puzzle's already
    INFO("what convertToWindow's plan from a search with a window refuses");
    const GridBoard g = cellBoard(14, true);
    const std::filesystem::path windowFolder = windowSavedAt(g, 3, 10, dir);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(windowFolder, st, true));
    const auto plan = [&] {
      return sliding::detail::planWindow(windowFolder, 3, 3, st.problemKey, st.searchKey, 1, true);
    };
    REQUIRE(plan().has_value());
    CHECK(plan()->sourceWindow == 3);
    CHECK(plan()->cutFiles.empty());
    sliding::detail::SavedSearch carriedOn = st;
    carriedOn.side[0].carriedFrom = st.side[0].depth;
    carriedOn.carriedVisited = st.visited;
    REQUIRE(sliding::detail::writeState(windowFolder, carriedOn));
    REQUIRE_FALSE(plan().has_value());
    CHECK(plan().error().message.ends_with(" is carried on as the relaxed puzzle's already"));
    std::filesystem::remove_all(dir);
    const std::filesystem::path fullFolder = fullSavedAt(g, 3, 10, dir);
    sliding::detail::SavedSearch full;
    REQUIRE(sliding::detail::readState(fullFolder, full, true));
    const auto fromFull = sliding::detail::planWindow(fullFolder, 3, 3, full.problemKey,
                                                      full.searchKey, 1, true);
    REQUIRE_FALSE(fromFull.has_value());
    CHECK(fromFull.error().message.ends_with(
        " keeps every level: it is not one with a window of levels"));
  }
  std::filesystem::remove_all(dir);
}

// The saved search deleted once it is no longer needed
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b): a search carried on as the
// relaxed puzzle's from a saved search that keeps every level deletes that
// saved search by itself at the first save after which each of its ends
// has made its first level, and at no other moment: there after the
// switch, after the first end's first level and through every level that
// end makes before the other's first, gone with the save after the
// second's. On the deep cell board cut where the ends make their first
// levels one after the other, and where one end makes several levels
// before the other makes its first; with the saved search's older levels
// in an offload folder, which goes with it; on a board with two empty
// cells and one with copies of a piece. Kept (SlideSettings::keepSaved),
// the run is the same search.
TEST_CASE("sliding: a search carried on from a saved search deletes it once each end has made its "
          "first level",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed");
  const GridBoard deep = deepCellBoard(10);
  using Made = std::array<unsigned int, 2>;
  {
    INFO("the deep cell board, 3 + 3 moves deep: the ends' first levels one after the other");
    const FreedRun r = freedAtItsPoint(deep, 3, 6, false, false, scratch.path());
    CHECK(r.cuts == Made{3, 3});
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made == Made{1, 1});
    CHECK(r.bytes > 1000);
  }
  {
    INFO("the deep cell board, 3 + 1 moves deep: one end makes three levels before the other's "
         "first");
    const FreedRun r = freedAtItsPoint(deep, 3, 4, false, false, scratch.path());
    CHECK(r.cuts == Made{3, 1});
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made[0] + r.made[1] == 4);
    CHECK(std::max(r.made[0], r.made[1]) == 3);
  }
  {
    INFO("the deep cell board, 3 + 3 moves deep, its older levels in an offload folder");
    const FreedRun r = freedAtItsPoint(deep, 3, 6, false, true, scratch.path());
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made == Made{1, 1});
  }
  {
    INFO("the wide heart with copies (two empty cells, levels of hundreds)");
    const FreedRun r = freedAtItsPoint(wideHeartBoard(true, 3), 6, 12, false, false, scratch.path());
    CHECK(r.cuts == Made{6, 6});
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made[0] + r.made[1] == 3);
  }
  // (stage 11) the saved search in ranked keys, switched in one pass: the
  // same points
  {
    INFO("the deep cell board saved in ranked keys, 3 + 3 moves deep");
    const FreedRun r = freedAtItsPoint(deep, 3, 6, false, false, scratch.path(), true);
    CHECK(r.cuts == Made{3, 3});
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made == Made{1, 1});
    CHECK(r.bytes > 1000);
  }
  {
    INFO("the deep cell board saved in ranked keys, 3 + 1 moves deep");
    const FreedRun r = freedAtItsPoint(deep, 3, 4, false, false, scratch.path(), true);
    CHECK(r.cuts == Made{3, 1});
    CHECK_FALSE(r.atMeeting);
    CHECK(std::max(r.made[0], r.made[1]) == 3);
  }
  {
    INFO("the deep cell board saved in ranked keys, 3 + 3 moves deep, its older levels in an "
         "offload folder");
    const FreedRun r = freedAtItsPoint(deep, 3, 6, false, true, scratch.path(), true);
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made == Made{1, 1});
  }
  {
    INFO("the deep cell board saved in ranked keys, a move short of its fewest: to the path");
    const FreedRun r = freedAtItsPoint(deep, 3, 0, true, false, scratch.path(), true);
    CHECK(r.atMeeting);
    CHECK(r.afterHalves);
  }
}

// Ends that meet before both have made a first level (audit B's fix): the
// saved search is kept through the halves of the path, the meeting's state
// naming it, and deleted once the path is whole and taken, right before the
// meeting's folder goes: a path refused (the bound of a search carried on
// as the relaxed puzzle's broken) must find it as it was. The deep cell
// board cut so that the second level made, the other end's first, is the
// one that meets, and a move short of its fewest (the first level made
// meets); mini heart 20, where one end makes every level and meets the
// other's edge; the heart fixture, whose ends hold an arrangement in common
// as they are carried on (met before any level). Each to its path, which is
// the path of the same search with the saved search kept. Asked for the
// meeting alone, such a search saves nothing at its meeting and is over:
// the saved search stays. So does that of a board without a path whose
// search ends before its second end has made a level.
TEST_CASE("sliding: a search carried on from a saved search whose ends meet deletes it once the "
          "path through their meeting is joined",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_met");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard deep = deepCellBoard(10);
  {
    INFO("the deep cell board, 4 + 4 moves deep: the second level made meets");
    const FreedRun r = freedAtItsPoint(deep, 3, 8, true, false, scratch.path());
    CHECK(r.cuts == std::array<unsigned int, 2>{4, 4});
    CHECK(r.atMeeting);
    CHECK(r.afterHalves);
  }
  {
    INFO("the deep cell board, a move short of its fewest: the first level made meets");
    const FreedRun r = freedAtItsPoint(deep, 3, 0, true, false, scratch.path());
    CHECK(r.atMeeting);
    CHECK(r.afterHalves);
  }
  {
    INFO("mini heart 20, 4 + 3 moves deep: one end makes every level");
    const FreedRun r = freedAtItsPoint(miniHeartBoard(20, 4), 6, 7, true, false, scratch.path());
    CHECK(r.atMeeting);
    CHECK(r.afterHalves);
  }
  {
    INFO("the fixture slide_relaxed_heart: met as the ends are carried on");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    GridBoard g;
    g.puz = std::move(heart);
    g.start = std::make_unique<Assembly>(fixtureStart(g.puz, 0));
    const std::filesystem::path fullFolder = fullSavedAt(g, 6, 0, dir);
    const SavedFull full = savedFullIn(fullFolder);
    const std::uint64_t bytes = full.freeable();
    SlideSearch s = efficiencySearch(6, dir, true);
    s.keepSaved = false;
    FreeWatch watch(full, dir / searchName(g.puz, g.pr(), *g.start, s).folder);
    // the meeting's state as the halves begin: it names the saved search,
    // which is whole
    std::optional<sliding::detail::SavedSearch> atHalves;
    watch.watch(s, [&](const std::string& line) {
      if (line.starts_with(kTwoHalves)) {
        sliding::detail::SavedSearch st;
        if (sliding::detail::readState(watch.carried, st, true) && full.now() == FullNow::Whole) {
          atHalves = st;
        }
      }
    });
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
    INFO(watch.firstWrong());
    CHECK(watch.wrong.empty());
    REQUIRE(path.has_value());
    CHECK(watch.log.says("hold an arrangement in common as they were carried on"));
    CHECK(s.wallRepeats.empty());
    REQUIRE(atHalves.has_value());
    CHECK(atHalves->met);
    CHECK(atHalves->source.toFree);
    CHECK(atHalves->source.bytes == 0);
    CHECK(atHalves->source.searchKey == folderKey(fullFolder));
    REQUIRE(watch.goneAt.has_value());
    CHECK(watch.goneAt->met);
    CHECK(watch.goneAt->source.bytes == bytes);
    CHECK(watch.needed >= 3);
    REQUIRE(s.freed.has_value());
    CHECK(s.freed->deleted);
    CHECK(s.freed->bytes == bytes);
    CHECK(watch.log.says(" no longer needs it, the path through the arrangement its two ends met "
                         "at being whole."));
    CHECK(watch.at(kTwoHalves) < watch.at(kNoLongerNeeds));
    CHECK(watch.at(kIsDeleted) < watch.at("The two halves of the path are joined: "));
    CHECK(std::filesystem::is_empty(dir));
  }
  // asked for the meeting alone: nothing saved at the meeting, the search
  // over, the saved search as it was
  for (const unsigned int depth : {8U, 0U}) {
    INFO("the deep cell board to its meeting alone, saved " << depth << " moves deep");
    const std::filesystem::path fullFolder = fullSavedAt(deep, 3, depth, dir);
    const SavedFull full = savedFullIn(fullFolder);
    SlideSearch s = efficiencySearch(3, dir, true);
    s.keepSaved = false;
    s.meetingOnly = true;
    FreeWatch watch(full, dir / searchName(deep.puz, deep.pr(), *deep.start, s).folder);
    watch.watch(s);
    CHECK_FALSE(findSlidePath(deep.puz, deep.pr(), *deep.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Met);
    CHECK(watch.wrong.empty());
    CHECK(watch.due + watch.deleted + watch.done == 0);
    CHECK_FALSE(s.freed.has_value());
    CHECK(full.now() == FullNow::Whole);
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
  }
  {
    INFO("cell board 14, no path: over before its second end has made a level");
    const GridBoard none = cellBoard(14, true);
    const std::filesystem::path fullFolder = fullSavedAt(none, 3, 24, dir);
    const SavedFull full = savedFullIn(fullFolder);
    SlideSearch s = efficiencySearch(3, dir, true);
    s.keepSaved = false;
    FreeWatch watch(full, dir / searchName(none.puz, none.pr(), *none.start, s).folder);
    watch.watch(s);
    CHECK_FALSE(findSlidePath(none.puz, none.pr(), *none.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::NoPath);
    CHECK(s.wallRepeats.size() == 1);
    CHECK(watch.wrong.empty());
    CHECK(watch.needed >= 1);
    CHECK_FALSE(s.freed.has_value());
    CHECK(full.now() == FullNow::Whole);
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
  }
  std::filesystem::remove_all(dir);
}

namespace {

// The deep cell board's saved search, 3 + 3 moves deep, for the cases that
// stop, kill and damage a search made from it at chosen points: the work
// folder with that saved search alone kept aside, to begin each case from
// (`fresh`), and the search made from it run to its meeting with the saved
// search kept, to compare every other run with (its levels, its meeting,
// what it visited).
struct FreeCase {
  GridBoard g = deepCellBoard(10);
  std::filesystem::path root;
  std::filesystem::path dir;
  std::filesystem::path aside;
  std::string fullName;
  std::filesystem::path carried;
  std::vector<std::string> levels;
  SlideSearch kept;

  explicit FreeCase(const std::filesystem::path& scratch)
      : root(scratch), dir(scratch / "work"), aside(scratch / "aside") {
    const std::filesystem::path fullFolder = fullSavedAt(g, 3, 6, dir);
    fullName = fullFolder.filename().string();
    std::filesystem::remove_all(aside);
    std::filesystem::copy(dir, aside, std::filesystem::copy_options::recursive);
    kept = mode(dir, true);
    carried = dir / searchName(g.puz, g.pr(), *g.start, kept).folder;
    LevelSizes sizes;
    sizes.watch(kept);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, kept).has_value());
    REQUIRE(kept.outcome == SlideOutcome::Met);
    REQUIRE(kept.wallRepeats.size() == 2);
    levels = sizes.lines;
    // (two levels before the saved search is deleted, and some after)
    REQUIRE(levels.size() >= 3);
    kept.onLevel = nullptr;
  }

  // The search made from the saved search in `work`, to its meeting alone.
  [[nodiscard]] static SlideSearch mode(const std::filesystem::path& work, bool keep) {
    SlideSearch s = efficiencySearch(3, work, true);
    s.keepSaved = keep;
    s.meetingOnly = true;
    return s;
  }
  // The work folder with the saved search alone, as it was first; and a
  // copy of a work folder (as a run killed at that moment leaves it) made
  // the work folder of `at`.
  void fresh() const {
    std::filesystem::remove_all(dir);
    std::filesystem::copy(aside, dir, std::filesystem::copy_options::recursive);
  }
  static void copy(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::filesystem::remove_all(to);
    std::filesystem::copy(from, to, std::filesystem::copy_options::recursive);
  }
  [[nodiscard]] std::filesystem::path fullIn(const std::filesystem::path& work) const {
    return work / fullName;
  }
  [[nodiscard]] std::filesystem::path carriedIn(const std::filesystem::path& work) const {
    return work / carried.filename();
  }
  // The search of `s` (in the work folder `work`) run, watched against the
  // saved search `full`; `at`, when not empty: a stop of `kind` asked for as
  // the search tells the first line that holds it.
  struct Ran {
    SlideSearch search;
    std::vector<std::string> levels;
    std::vector<SlideFreed> told;
    std::unique_ptr<FreeWatch> watch;
    bool asked = false;
  };
  [[nodiscard]] Ran run(SlideSearch s, const SavedFull& full, const std::filesystem::path& work,
                        const std::string& at = "", StopKind kind = StopKind::Pause,
                        const std::function<void(const std::string&)>& also = nullptr) const {
    Ran out;
    out.watch = std::make_unique<FreeWatch>(full, carriedIn(work));
    const StopSource stop;
    s.stop = stop.token();
    LevelSizes sizes;
    sizes.watch(s);
    bool asked = false;
    out.watch->watch(s, [&](const std::string& line) {
      if (!at.empty() && !asked && line.find(at) != std::string::npos) {
        asked = true;
        stop.request(kind);
      }
      if (also) {
        also(line);
      }
    });
    s.onFreed = [&](const SlideFreed& f) { out.told.push_back(f); };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    INFO("told with the saved search not as the state asks: " << out.watch->firstWrong());
    CHECK(out.watch->wrong.empty());
    out.asked = asked;
    out.levels = sizes.lines;
    s.onLog = nullptr;
    s.onLevel = nullptr;
    s.onFreed = nullptr;
    out.search = std::move(s);
    return out;
  }
  // The search ended where the kept one did: the same meeting, as much
  // visited, and nothing left in the work folder (asked for the meeting
  // alone, it is over); `before` and its own levels are the kept one's.
  void sameEnd(const Ran& last, std::vector<std::string> before,
               const std::filesystem::path& work) const {
    CHECK(last.search.outcome == SlideOutcome::Met);
    REQUIRE(last.search.meeting.has_value());
    CHECK(last.search.meeting->fromStart == kept.meeting->fromStart);
    CHECK(last.search.meeting->fromGoal == kept.meeting->fromGoal);
    CHECK(last.search.visited == kept.visited);
    CHECK(last.search.carriedFrom == kept.carriedFrom);
    before.insert(before.end(), last.levels.begin(), last.levels.end());
    CHECK(before == levels);
    CHECK(std::filesystem::is_empty(work));
  }
};

}  // namespace

// A stop at every point from the switch to the deletion and after it
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b), a pause and an abort each:
// while the saved search's levels are written again; with the search made
// and taken up, before any level; between the two ends' first levels; with
// the save that frees the saved search on the disk and the deletion not
// begun; with the saved search read, checked and counted and the deletion
// about to begin (audit B: the stop is looked at again right before it);
// after the deletion. What is on the disk then, and what the search
// carried on (after a pause) or made again (after an abort) does:
//  - a pause before the deletion leaves the saved search as it was and the
//    search made as it stood (none, while its levels were written); carried
//    on, the search deletes the saved search at its point, and where its
//    state already said it no longer needed it, as it is taken up, before
//    anything else;
//  - an abort before the deletion throws the search made away and leaves
//    the saved search as it was: the search is made from it again;
//  - the deletion is never begun once a stop has been asked for;
//  - after the deletion a pause leaves the search made, which goes on, and
//    an abort leaves nothing.
// Every run ends at the meeting of the search run in one go, with its
// levels.
TEST_CASE("sliding: a search carried on from a saved search is stopped before and after it "
          "deletes it",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_stops");
  const FreeCase c(scratch.path());
  struct Point {
    const char* what;
    std::string at;
    // after a pause there: the search made is saved; its state names the
    // saved search as still to delete, and says it no longer needs it
    bool made;
    bool named;
    bool due;
    // the saved search is gone
    bool gone;
  };
  const std::vector<Point> points = {
      {"while the levels are written again", " is written again in the relaxed puzzle's keys: ",
       false, false, false, false},
      {"taken up, before any level", "Carried on the saved search in ", true, true, false, false},
      {"between the two ends' first levels", kFirstLevel, true, true, false, false},
      {"the save that frees it written, the deletion not begun", kNoLongerNeeds, true, true, true,
       false},
      {"the saved search read and counted, the deletion about to begin", kBegins, true, true, true,
       false},
      {"after the deletion", kIsDeleted, true, false, false, true},
  };
  for (const Point& point : points) {
    for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
      const bool abort = kind == StopKind::Abort;
      INFO(point.what << ": " << (abort ? "an abort" : "a pause"));
      c.fresh();
      const SavedFull full = savedFullIn(c.fullIn(c.dir));
      const std::uint64_t bytes = full.freeable();
      const FreeCase::Ran first = c.run(FreeCase::mode(c.dir, false), full, c.dir, point.at, kind);
      REQUIRE(first.asked);
      CHECK(first.search.outcome == SlideOutcome::Stopped);
      CHECK(first.search.saved == !abort);
      CHECK(full.now() == (point.gone ? FullNow::Gone : FullNow::Whole));
      // (nothing half made: no folder but the saved search's and, after a
      // pause, the search's)
      std::set<std::string> folders;
      if (!point.gone) {
        folders.insert(c.fullName);
      }
      if (point.made && !abort) {
        folders.insert(c.carried.filename().string());
      }
      CHECK(foldersIn(c.dir) == folders);
      CHECK(first.search.freed.has_value() == point.gone);
      CHECK(first.told.size() == (point.gone ? 1U : 0U));
      if (point.due) {
        // the deletion not begun once a stop is asked for
        CHECK(first.watch->log.says("A stop was asked for: the saved search in " +
                                    c.fullIn(c.dir).string() + " is left as it is for now."));
        CHECK(first.watch->deleted == 0);
      }
      if (point.made && !abort) {
        sliding::detail::SavedSearch st;
        REQUIRE(sliding::detail::readState(c.carried, st, true));
        CHECK(st.source.toFree == point.named);
        if (point.named) {
          CHECK(st.source.searchKey == folderKey(c.fullIn(c.dir)));
          CHECK(noLongerNeeds(st) == point.due);
          // (a deletion held off by a stop is not begun: no bytes kept)
          CHECK(st.source.bytes == 0);
        }
      }
      if (abort && point.gone) {
        // an abort after the deletion: nothing is left
        CHECK(std::filesystem::is_empty(c.dir));
        continue;
      }
      // carried on (or, after an abort, made again from the saved search,
      // which is as it was): to the same meeting, the saved search deleted
      // on the way where it was not yet
      const FreeCase::Ran rest = c.run(FreeCase::mode(c.dir, false), full, c.dir);
      c.sameEnd(rest, abort ? std::vector<std::string>{} : first.levels, c.dir);
      CHECK(rest.search.resumed);
      CHECK(rest.search.convertedFrom.empty() == (point.made && !abort));
      CHECK(rest.told.size() == (point.gone ? 0U : 1U));
      if (!point.gone) {
        REQUIRE(rest.search.freed.has_value());
        CHECK(rest.search.freed->deleted);
        CHECK(rest.search.freed->bytes == bytes);
        CHECK(rest.search.freed->folder == c.fullIn(c.dir).string());
      }
      if (point.due && !abort) {
        // its state said so already: deleted as the search is taken up,
        // before it is told as carried on and before any level
        const std::ptrdiff_t deleted = rest.watch->at(kIsDeleted);
        const std::ptrdiff_t takenUp = rest.watch->at("Carried on the saved search in ");
        REQUIRE(deleted >= 0);
        CHECK(deleted < takenUp);
        CHECK(rest.watch->needed == 0);
      }
    }
  }
}

// A run killed at each point from the switch to the deletion and after
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b): the work folder copied as
// the search tells a line is what a run killed there leaves, and the
// search carried on in the copy does what it must. Killed between the two
// ends' first levels (the state on the disk still at the cuts): the levels
// are made again and the saved search deleted at its point. Killed with
// the save that frees it written and the deletion not begun: deleted as
// the search is taken up, before anything else. Killed in the middle of
// the deletion (the saved search's state renamed, some of its files gone;
// or nothing but that state left; or an empty folder): no saved search is
// there any more for anyone, and the search taken up deletes what is left.
// Killed after the deletion, before the state said so: nothing is there to
// delete, and the state says so from then on. Every search ends at the
// meeting of the one run in one go.
//
// What is told (audit B): the bytes freed are the whole saved search's, as
// the search's state held them before anything of it went, however much of
// it the run that was killed had deleted already; and a deletion that had
// got to its end is still told, once. A state from before the bytes were
// kept (the deletion cut short by a build without them) tells what was
// left.
TEST_CASE("sliding: a search carried on from a saved search and killed deletes it when it is "
          "taken up",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_killed");
  const FreeCase c(scratch.path());
  const std::filesystem::path between = scratch.path() / "killed-between";
  const std::filesystem::path saved = scratch.path() / "killed-saved";
  const std::filesystem::path begun = scratch.path() / "killed-begun";
  const std::filesystem::path deleted = scratch.path() / "killed-deleted";
  // one run, the work folder copied at four lines
  c.fresh();
  std::uint64_t whole = 0;
  {
    const SavedFull full = savedFullIn(c.fullIn(c.dir));
    whole = full.freeable();
    int firsts = 0;
    SlideSearch s = FreeCase::mode(c.dir, false);
    FreeWatch watch(full, c.carried);
    watch.watch(s, [&](const std::string& line) {
      if (line.find(kFirstLevel) != std::string::npos && ++firsts == 1) {
        FreeCase::copy(c.dir, between);
      } else if (line.find(kNoLongerNeeds) != std::string::npos) {
        FreeCase::copy(c.dir, saved);
      } else if (line.find(kBegins) != std::string::npos) {
        FreeCase::copy(c.dir, begun);
      } else if (line.find(kIsDeleted) != std::string::npos) {
        FreeCase::copy(c.dir, deleted);
      }
    });
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    CHECK(watch.wrong.empty());
    REQUIRE(std::filesystem::is_directory(between));
    REQUIRE(std::filesystem::is_directory(saved));
    REQUIRE(std::filesystem::is_directory(begun));
    REQUIRE(std::filesystem::is_directory(deleted));
    REQUIRE(s.freed.has_value());
    CHECK(s.freed->bytes == whole);
  }
  REQUIRE(whole > 1000);
  // The levels the state of the search in a copied work folder holds since
  // the switch, as the kept run told them: what a search carried on there
  // makes comes after them.
  const auto heldIn = [&](const std::filesystem::path& work) {
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(c.carriedIn(work), st, true));
    const std::size_t made = st.side[0].depth + st.side[1].depth - 6;
    REQUIRE(made <= c.levels.size());
    return std::vector<std::string>(c.levels.begin(),
                                    c.levels.begin() + static_cast<std::ptrdiff_t>(made));
  };
  // (a saved search that is gone already, for a watch of a search taken up
  // after it was deleted)
  const auto goneFrom = [](const std::filesystem::path& folder) {
    SavedFull gone;
    gone.folder = folder;
    gone.folders = {folder};
    gone.was.emplace_back();
    return gone;
  };

  {
    INFO("killed between the two ends' first levels");
    // (the first level is made, its save not written: the state at the cuts)
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(c.carriedIn(between), st, true));
    CHECK(st.source.toFree);
    CHECK(st.side[0].depth + st.side[1].depth == 6);
    CHECK_FALSE(noLongerNeeds(st));
    const SavedFull full = savedFullIn(c.fullIn(between));
    const std::uint64_t bytes = full.freeable();
    // (the mode alone, as a later Continue may ask)
    SlideSearch s = efficiencySearch(3, between, false);
    s.keepSaved = false;
    s.meetingOnly = true;
    const FreeCase::Ran ran = c.run(s, full, between);
    c.sameEnd(ran, {}, between);
    REQUIRE(ran.search.freed.has_value());
    CHECK(ran.search.freed->deleted);
    CHECK(ran.search.freed->bytes == bytes);
    CHECK(ran.search.wallRepeats.size() == 2);
    CHECK(ran.watch->needed >= 1);
  }
  // killed with the save that frees it written and the deletion not begun,
  // and killed as the deletion begins (the saved search checked and counted,
  // the bytes in the search's state, nothing deleted yet): the same
  for (const std::filesystem::path* from : {&saved, &begun}) {
    INFO((from == &saved ? "killed with the save that frees it written, the deletion not begun"
                         : "killed as the deletion begins, its bytes in the search's state"));
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(c.carriedIn(*from), st, true));
    CHECK(st.source.toFree);
    CHECK(noLongerNeeds(st));
    CHECK(st.source.bytes == (from == &saved ? 0 : whole));
    const SavedFull full = savedFullIn(c.fullIn(*from));
    REQUIRE(full.now() == FullNow::Whole);
    const std::uint64_t bytes = full.freeable();
    CHECK(bytes == whole);
    const std::filesystem::path work = scratch.path() / "work-saved";
    FreeCase::copy(*from, work);
    const SavedFull copied = savedFullIn(c.fullIn(work));
    const std::vector<std::string> held = heldIn(work);
    CHECK(held.size() == 2);
    const FreeCase::Ran ran = c.run(FreeCase::mode(work, false), copied, work);
    c.sameEnd(ran, held, work);
    REQUIRE(ran.search.freed.has_value());
    CHECK(ran.search.freed->deleted);
    CHECK(ran.search.freed->bytes == bytes);
    CHECK(ran.search.freed->folder == c.fullIn(work).string());
    CHECK(ran.told.size() == 1);
    // before anything else: no line told with it still needed, deleted
    // before the search is told as carried on, no first level made again
    CHECK(ran.watch->needed == 0);
    CHECK(ran.watch->at(kIsDeleted) >= 0);
    CHECK(ran.watch->at(kIsDeleted) < ran.watch->at("Carried on the saved search in "));
    CHECK(ran.search.wallRepeats.empty());
  }
  // killed in the middle of the deletion: what removeSearchFolder leaves at
  // each of its steps, made here from the copy taken as the deletion began
  // (the bytes it frees in the search's state), and from the one before it
  // (none there: a deletion cut short by a build that kept none)
  struct Cut {
    const char* what;
    // the saved search's files left beside its renamed state (0: none; -1:
    // not even that state, an empty folder)
    int left;
    // whether the search's state holds the bytes the deletion frees
    bool counted;
  };
  for (const Cut& cut : {Cut{"its state renamed, nothing deleted yet", 1000, true},
                         Cut{"its state renamed, two of its files left", 2, true},
                         Cut{"nothing but its renamed state left", 0, true},
                         Cut{"an empty folder left", -1, true},
                         Cut{"two of its files left, no bytes in the search's state", 2, false},
                         Cut{"an empty folder left, no bytes in the search's state", -1, false}}) {
    INFO("killed in the deletion: " << cut.what);
    const std::filesystem::path work = scratch.path() / "work-cut";
    FreeCase::copy(cut.counted ? begun : saved, work);
    const std::filesystem::path folder = c.fullIn(work);
    std::filesystem::rename(folder / "state.bin", folder / sliding::detail::kStateDeleting);
    int kept = 0;
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::directory_iterator(folder)) {
      files.push_back(e.path());
    }
    std::ranges::sort(files);
    for (const std::filesystem::path& f : files) {
      if (f.filename() == sliding::detail::kStateDeleting) {
        if (cut.left < 0) {
          std::filesystem::remove(f);
        }
      } else if (++kept > cut.left) {
        std::filesystem::remove(f);
      }
    }
    // no saved search for anyone: not listed, nothing to carry on as it was
    // or to make a search from
    CHECK(savedFolders(c.g.puz, c.g.pr(), work.string()) ==
          std::vector<std::string>{c.carriedIn(work).string()});
    sliding::detail::SavedSearch none;
    CHECK_FALSE(sliding::detail::readState(folder, none, true));
    std::uint64_t leftBytes = 0;
    for (const auto& e : std::filesystem::directory_iterator(folder)) {
      leftBytes += e.file_size();
    }
    std::vector<std::string> all = heldIn(work);
    SlideSearch s = FreeCase::mode(work, false);
    LevelSizes sizes;
    sizes.watch(s);
    SlideLog log;
    // what is left of it is gone before the search is told as carried on
    bool goneFirst = false;
    s.onLog = [&](LogLevel, const std::string& line) {
      const std::lock_guard<std::mutex> lock(log.m);
      log.lines.push_back(line);
      if (line.starts_with("Carried on the saved search in ")) {
        goneFirst = !std::filesystem::exists(folder);
      }
    };
    std::vector<SlideFreed> told;
    s.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    CHECK(goneFirst);
    CHECK(s.outcome == SlideOutcome::Met);
    CHECK(s.visited == c.kept.visited);
    all.insert(all.end(), sizes.lines.begin(), sizes.lines.end());
    CHECK(all == c.levels);
    CHECK(std::filesystem::is_empty(work));
    if (cut.counted || cut.left >= 0) {
      // the whole saved search's bytes, whatever was left of it to delete
      // (without them in the state: what was left)
      REQUIRE(s.freed.has_value());
      CHECK(s.freed->deleted);
      CHECK_FALSE(s.freed->left);
      CHECK(s.freed->why.empty());
      CHECK(s.freed->bytes == (cut.counted ? whole : leftBytes));
      CHECK(told.size() == 1);
      CHECK(log.says("The saved search in " + folder.string() + kIsDeleted));
      if (cut.counted && cut.left < 1000) {
        CHECK(leftBytes < whole);
      }
    } else {
      // nothing was there to delete but the folder, and nothing says that
      // this search had begun to
      CHECK_FALSE(s.freed.has_value());
      CHECK(told.empty());
      CHECK(log.says("is not in " + folder.string() + " any more: nothing is deleted."));
    }
  }
  {
    INFO("killed after the deletion, before the state said so");
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(c.carriedIn(deleted), st, true));
    CHECK(st.source.toFree);
    CHECK(noLongerNeeds(st));
    CHECK(st.source.bytes == whole);
    CHECK_FALSE(std::filesystem::exists(c.fullIn(deleted)));
    const SavedFull gone = goneFrom(c.fullIn(deleted));
    const std::vector<std::string> held = heldIn(deleted);
    // taken up and stopped at once: nothing is there to delete, the deletion
    // that had got to its end is told, once, with what it freed, and the
    // state names none from now on
    SlideSearch stopped = FreeCase::mode(deleted, false);
    stopped.maxDepth = st.side[0].depth + st.side[1].depth;
    const FreeCase::Ran once = c.run(stopped, gone, deleted);
    CHECK(once.search.outcome == SlideOutcome::Stopped);
    CHECK(once.search.saved);
    REQUIRE(once.search.freed.has_value());
    CHECK(once.search.freed->deleted);
    CHECK(once.search.freed->bytes == whole);
    CHECK(once.search.freed->folder == c.fullIn(deleted).string());
    CHECK(once.told.size() == 1);
    CHECK(once.watch->log.says("The saved search in " + c.fullIn(deleted).string() + kIsDeleted));
    CHECK(once.watch->log.says("A run before this one deleted it, and ended before the search's "
                               "state said so."));
    CHECK_FALSE(once.watch->log.says("nothing is deleted"));
    sliding::detail::SavedSearch after;
    REQUIRE(sliding::detail::readState(c.carriedIn(deleted), after, true));
    CHECK_FALSE(after.source.toFree);
    CHECK(after.side[0].depth == st.side[0].depth);
    CHECK(after.side[1].depth == st.side[1].depth);
    // and on to the meeting, nothing told of it again
    const FreeCase::Ran ran = c.run(FreeCase::mode(deleted, false), gone, deleted);
    c.sameEnd(ran, held, deleted);
    CHECK_FALSE(ran.search.freed.has_value());
    CHECK(ran.told.empty());
    CHECK_FALSE(ran.watch->log.says(kIsDeleted));
    CHECK_FALSE(ran.watch->log.says("nothing is deleted"));
  }
}

// What is in the saved search's folder is deleted only while it is that
// saved search as it was when the search was made from it
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b; freeSavedSource): with the
// save that frees it written, the folder is given another search's state
// (another start's name, another problem's), a damaged state, the state of
// a search with a window of levels, that of the same search carried on
// since, or no state at all. Each is kept, every file of it, the log and
// what the search tells say why, and the search's state names nothing to
// delete from then on: it is not tried again. And a search asked to keep
// the saved search (SlideSettings::keepSaved) forgets the one its state
// names, with nothing deleted then or after.
TEST_CASE("sliding: a search carried on from a saved search keeps what is no longer that search",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_other");
  const FreeCase c(scratch.path());
  const std::filesystem::path saved = scratch.path() / "saved";
  const std::filesystem::path between = scratch.path() / "between";
  // stopped with the save that frees the saved search written, and, in a
  // run of its own, between the two ends' first levels
  c.fresh();
  {
    const SavedFull full = savedFullIn(c.fullIn(c.dir));
    const FreeCase::Ran ran = c.run(FreeCase::mode(c.dir, false), full, c.dir, kNoLongerNeeds);
    REQUIRE(ran.asked);
    REQUIRE(full.now() == FullNow::Whole);
    FreeCase::copy(c.dir, saved);
  }
  c.fresh();
  {
    const SavedFull full = savedFullIn(c.fullIn(c.dir));
    const FreeCase::Ran ran = c.run(FreeCase::mode(c.dir, false), full, c.dir, kFirstLevel);
    REQUIRE(ran.asked);
    FreeCase::copy(c.dir, between);
  }
  sliding::detail::SavedSearch was;
  REQUIRE(sliding::detail::readState(c.fullIn(saved), was, true));
  sliding::detail::SavedSearch made;
  REQUIRE(sliding::detail::readState(c.carriedIn(saved), made, true));
  REQUIRE(made.source.toFree);
  REQUIRE(noLongerNeeds(made));
  const unsigned int depth = made.side[0].depth + made.side[1].depth;

  struct Other {
    const char* what;
    std::function<void(const std::filesystem::path&)> change;
    std::string why;
  };
  const auto rewritten = [&](const std::function<void(sliding::detail::SavedSearch&)>& change) {
    return [&was, change](const std::filesystem::path& folder) {
      sliding::detail::SavedSearch st = was;
      change(st);
      REQUIRE(sliding::detail::writeState(folder, st));
    };
  };
  const std::vector<Other> others = {
      {"another start's search", rewritten([](sliding::detail::SavedSearch& st) { st.searchKey++; }),
       "it holds the saved search of another problem or start"},
      {"another problem's search",
       rewritten([](sliding::detail::SavedSearch& st) { st.problemKey ^= 1; }),
       "it holds the saved search of another problem or start"},
      {"a damaged state",
       [](const std::filesystem::path& folder) {
         std::filesystem::resize_file(folder / "state.bin", 21);
       },
       "its state.bin is damaged, or of a version this one does not read"},
      {"a search with a window of levels",
       rewritten([](sliding::detail::SavedSearch& st) {
         st.window = 3;
         st.visitedSets.clear();
         st.goalVisitedSets.clear();
         for (sliding::detail::SavedSide& side : st.side) {
           side.stored = {{side.depth - 2, side.stored.back().second}};
         }
       }),
       "the search in it keeps a window of levels"},
      {"the same search carried on since",
       rewritten([](sliding::detail::SavedSearch& st) { st.visited += 5; }),
       "it was carried on since"},
      {"no state",
       [](const std::filesystem::path& folder) { std::filesystem::remove(folder / "state.bin"); },
       "it holds no saved search: there is no state.bin in it"},
  };
  for (const Other& other : others) {
    INFO(other.what);
    const std::filesystem::path work = scratch.path() / "work-other";
    FreeCase::copy(saved, work);
    const std::filesystem::path folder = c.fullIn(work);
    other.change(folder);
    // (its files as they are now; none of them in an offload folder)
    const SavedFull full = savedFullAs(folder, sliding::detail::SavedSearch{});
    // taken up, and stopped at once: kept, and told why
    SlideSearch s = FreeCase::mode(work, false);
    s.maxDepth = depth;
    SlideLog log;
    log.watch(s);
    std::vector<SlideFreed> told;
    s.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Stopped);
    CHECK(s.saved);
    CHECK(full.now() == FullNow::Whole);
    REQUIRE(s.freed.has_value());
    CHECK_FALSE(s.freed->deleted);
    CHECK(s.freed->bytes == 0);
    CHECK(s.freed->folder == folder.string());
    INFO(s.freed->why);
    CHECK(s.freed->why.find(other.why) != std::string::npos);
    REQUIRE(told.size() == 1);
    CHECK(told[0].why == s.freed->why);
    CHECK(log.says("but what is in " + folder.string() + " is not deleted: " + s.freed->why +
                   ". It is kept as it is."));
    CHECK_FALSE(log.says(kIsDeleted));
    sliding::detail::SavedSearch after;
    REQUIRE(sliding::detail::readState(c.carriedIn(work), after, true));
    CHECK_FALSE(after.source.toFree);
    // not tried again: on to the meeting with nothing said of it, the
    // folder still as it was
    SlideSearch rest = FreeCase::mode(work, false);
    SlideLog restLog;
    restLog.watch(rest);
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, rest).has_value());
    CHECK(rest.outcome == SlideOutcome::Met);
    CHECK(rest.visited == c.kept.visited);
    CHECK_FALSE(rest.freed.has_value());
    CHECK_FALSE(restLog.says("is not deleted"));
    CHECK(full.now() == FullNow::Whole);
    CHECK(foldersIn(work) == std::set<std::string>{c.fullName});
  }

  // Asked to keep it: a search whose state names the saved search as still
  // to delete forgets it as it is taken up, whether or not it still needs
  // it, and nothing is deleted in that run or a later one without the
  // option.
  for (const std::filesystem::path* from : {&between, &saved}) {
    INFO((from == &between ? "kept, taken up between the two ends' first levels"
                           : "kept, taken up with the save that frees it written"));
    const std::filesystem::path work = scratch.path() / "work-kept";
    FreeCase::copy(*from, work);
    const SavedFull full = savedFullIn(c.fullIn(work));
    sliding::detail::SavedSearch before;
    REQUIRE(sliding::detail::readState(c.carriedIn(work), before, true));
    REQUIRE(before.source.toFree);
    SlideSearch s = FreeCase::mode(work, true);
    s.maxDepth = before.side[0].depth + before.side[1].depth;
    SlideLog log;
    log.watch(s);
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(s.freed.has_value());
    CHECK(log.says("The saved search in " + c.fullIn(work).string() +
                   ", which this search was made from, is kept, as asked: this search will not "
                   "delete it."));
    sliding::detail::SavedSearch after;
    REQUIRE(sliding::detail::readState(c.carriedIn(work), after, true));
    CHECK_FALSE(after.source.toFree);
    CHECK(stateMagic(c.carriedIn(work)) == "BTSLSV08");
    CHECK(full.now() == FullNow::Whole);
    SlideSearch rest = FreeCase::mode(work, false);
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, rest).has_value());
    CHECK(rest.outcome == SlideOutcome::Met);
    CHECK(rest.visited == c.kept.visited);
    CHECK_FALSE(rest.freed.has_value());
    CHECK(full.now() == FullNow::Whole);
    CHECK(foldersIn(work) == std::set<std::string>{c.fullName});
  }

  // Its levels in an offload folder that is not there as it is deleted (a
  // drive or share not connected): the saved search is deleted, and what
  // the search tells says that those levels are left where they are.
  {
    INFO("its offload folder not connected");
    const std::filesystem::path work = scratch.path() / "work-away";
    FreeCase::copy(saved, work);
    const std::filesystem::path folder = c.fullIn(work);
    const std::filesystem::path away =
        std::filesystem::absolute(scratch.path() / "not-there" / folder.filename());
    sliding::detail::SavedSearch named;
    REQUIRE(sliding::detail::readState(folder, named, true));
    named.offloadDirs = {away.string()};
    for (sliding::detail::SavedSide& side : named.side) {
      side.storedAt.assign(side.stored.size(), 0);
    }
    // (its oldest level named there, its file gone with the folder)
    REQUIRE_FALSE(named.side[0].stored.empty());
    named.side[0].storedAt[0] = 1;
    std::filesystem::remove(folder / named.side[0].stored[0].second);
    REQUIRE(sliding::detail::writeState(folder, named));
    REQUIRE(stateMagic(folder) == "BTSLSV05");
    SlideSearch s = FreeCase::mode(work, false);
    SlideLog log;
    log.watch(s);
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Met);
    REQUIRE(s.freed.has_value());
    CHECK(s.freed->deleted);
    CHECK(s.freed->why == "its levels in the offload folder " + away.string() +
                              " could not be found there (a drive or network share that is not "
                              "connected?) and are left there");
    CHECK(log.says("each of its ends having made its first level since. But its levels in the "
                   "offload folder " + away.string() + " could not be found there"));
    CHECK(std::filesystem::is_empty(work));
  }

  // What throws a problem's saved searches away (discardSaved: Solve,
  // Abort, the solve's end) takes what a deletion cut short left too,
  // though it is no saved search any more and is not listed as one.
  {
    INFO("discardSaved after a deletion cut short");
    const std::filesystem::path work = scratch.path() / "work-discard";
    FreeCase::copy(saved, work);
    const std::filesystem::path folder = c.fullIn(work);
    std::filesystem::rename(folder / "state.bin", folder / sliding::detail::kStateDeleting);
    CHECK(savedFolders(c.g.puz, c.g.pr(), work.string()) ==
          std::vector<std::string>{c.carriedIn(work).string()});
    CHECK(sliding::detail::cutShortFolders(work, sliding::detail::problemKeyOf(c.g.puz, c.g.pr())) ==
          std::vector<std::filesystem::path>{folder});
    // (another problem's is not this one's to delete)
    CHECK(sliding::detail::cutShortFolders(work, 12345).empty());
    discardSaved(c.g.puz, c.g.pr(), work.string());
    CHECK(std::filesystem::is_empty(work));
  }
}

// A failing disk at the points of the deletion (docs/SLIDE-RELAXED-SWITCH-
// PLAN.md, stage 6b). The saved search is deleted only after the save that
// frees it is whole on the disk: a disk that fails as that save is written
// leaves the search as it was last saved (one end's first level made, the
// other's wall still there) and the saved search as it was, and the search
// carried on deletes it at its point. A disk that fails as the state is
// written again after the deletion (to say that nothing is left to delete)
// costs nothing: the search goes on, and its next save says so. And with a
// disk that fails after so many bytes written, further and further on from
// the switch itself, every run leaves the saved search whole or a search
// made from it that needs nothing of it, until one gets through to the
// meeting.
TEST_CASE("sliding: a search carried on from a saved search on a failing disk deletes it only once "
          "its save is whole",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_disk");
  const FreeCase c(scratch.path());
  // every set a file, so that only the state is written at a save
  const auto mode = [&] {
    SlideSearch s = FreeCase::mode(c.dir, false);
    s.memoryLevelBytes = 1;
    return s;
  };
#ifndef _WIN32
  {
    INFO("the disk full as the save that frees the saved search is written");
    c.fresh();
    const SavedFull full = savedFullIn(c.fullIn(c.dir));
    std::optional<test::FileSizeLimit> limit;
    int firsts = 0;
    const FreeCase::Ran first =
        c.run(mode(), full, c.dir, "", StopKind::Pause, [&](const std::string& line) {
          // (the second end's first level is whole: its save comes next)
          if (line.find(kFirstLevel) != std::string::npos && ++firsts == 2) {
            limit.emplace(16);
          }
        });
    limit.reset();
    REQUIRE(firsts == 2);
    CHECK(first.search.outcome == SlideOutcome::Disk);
    CHECK(first.search.saved);
    CHECK(first.watch->log.says("The search's state could not be written"));
    CHECK(first.watch->log.says("as it was last saved while it ran"));
    CHECK_FALSE(first.watch->log.says(kNoLongerNeeds));
    CHECK_FALSE(first.search.freed.has_value());
    CHECK(full.now() == FullNow::Whole);
    // as last saved: one end's first level made, the other at its cut with
    // its wall, every file the state names there
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(c.carried, st, true));
    CHECK(st.source.toFree);
    CHECK(st.side[0].depth + st.side[1].depth == 7);
    CHECK_FALSE(noLongerNeeds(st));
    CHECK(namedFilesThere(c.carried));
    const FreeCase::Ran rest = c.run(mode(), full, c.dir);
    c.sameEnd(rest, first.levels, c.dir);
    REQUIRE(rest.search.freed.has_value());
    CHECK(rest.search.freed->deleted);
    CHECK(rest.search.wallRepeats.size() == 1);
  }
  {
    INFO("the disk full as the state is written again after the deletion");
    c.fresh();
    const SavedFull full = savedFullIn(c.fullIn(c.dir));
    std::optional<test::FileSizeLimit> limit;
    bool failed = false;
    const FreeCase::Ran ran =
        c.run(mode(), full, c.dir, "", StopKind::Pause, [&](const std::string& line) {
          if (line.find(kIsDeleted) != std::string::npos) {
            limit.emplace(16);
          } else if (line.find("could not be written again in ") != std::string::npos) {
            failed = true;
            limit.reset();
          }
        });
    limit.reset();
    CHECK(failed);
    c.sameEnd(ran, {}, c.dir);
    REQUIRE(ran.search.freed.has_value());
    CHECK(ran.search.freed->deleted);
    // (told gone with the state still naming it, then with a state that
    // names none: the next save's)
    CHECK(ran.watch->deleted >= 2);
    CHECK(ran.watch->done >= 1);
  }
#endif
  {
    INFO("a disk that fails after so many bytes written");
    c.fresh();
    const SavedFull full = savedFullIn(c.fullIn(c.dir));
    int failures = 0;
    int freed = 0;
    bool through = false;
    std::vector<std::string> levels;
    for (std::uint64_t mark = 1; !through && mark < (std::uint64_t{1} << 30);
         mark += mark / 2 + 1) {
      INFO("the disk fails after " << mark << " bytes");
      SlideSearch s = mode();
      s.failWriteAt = mark;
      const FreeCase::Ran ran = c.run(s, full, c.dir);
      freed += static_cast<int>(ran.told.size());
      levels.insert(levels.end(), ran.levels.begin(), ran.levels.end());
      if (ran.search.outcome == SlideOutcome::Met) {
        through = true;
        CHECK(ran.search.visited == c.kept.visited);
        CHECK(ran.search.meeting->fromStart == c.kept.meeting->fromStart);
        CHECK(ran.search.meeting->fromGoal == c.kept.meeting->fromGoal);
        break;
      }
      REQUIRE(ran.search.outcome == SlideOutcome::Disk);
      failures++;
      // What is left can be carried on: the saved search whole and no
      // search made from it, or one whose state names files that are there
      // and, where the saved search is gone, needs nothing of it.
      sliding::detail::SavedSearch st;
      if (sliding::detail::readState(c.carried, st, true)) {
        CHECK(namedFilesThere(c.carried));
        if (full.now() == FullNow::Gone) {
          CHECK((!st.source.toFree || noLongerNeeds(st)));
        }
      } else {
        CHECK(full.now() == FullNow::Whole);
        CHECK(foldersIn(c.dir) == std::set<std::string>{c.fullName});
      }
    }
    CHECK(through);
    CHECK(failures >= 12);
    CHECK(freed == 1);
    CHECK(levels == c.levels);
    CHECK(full.now() == FullNow::Gone);
    CHECK(std::filesystem::is_empty(c.dir));
  }
}

// The other switches delete the saved search the same way
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b): a window of the board's
// own keys whose levels are links to the saved search's files, and one
// whose levels are written again in ranked keys (Efficiency mode on a board
// with ranked keys and no relaxed puzzle). Their state names the saved
// search while it is still to be deleted (BTSLSV08, with no cut and no
// wall) and is the window's own again after (BTSLSV03). The linked window
// goes on reading every level once the saved search's names of them are
// gone: its files are its own then (one name each), and deleting the saved
// search freed what it held no link to. Each run is the search with the
// saved search kept, level for level, to the same path.
TEST_CASE("sliding: the windows of the board's own keys delete the saved search they were made "
          "from",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_own");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path nas = scratch.path() / "nas";
  {
    INFO("the linked window: settled heart board 284");
    const GridBoard g = settledHeartBoard(284);
    const auto windowed = [&](bool keep) {
      SlideSearch s = nestedSearch(3);
      s.threads = 3;
      s.window = 3;
      s.windowFromSaved = true;
      s.keepSaved = keep;
      s.workDir = dir.string();
      return s;
    };
    const std::filesystem::path fullFolder = fullSavedAt(g, 3, 7, dir);
    const FreedRun r = freedRun(g, fullFolder, dir, nas, true, true, windowed);
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made[0] + r.made[1] >= 2);

    // stopped before and after: the state and the links
    const std::filesystem::path full = fullSavedAt(g, 3, 7, dir);
    const std::filesystem::path window = dir / searchName(g.puz, g.pr(), *g.start, windowed(true)).folder;
    const auto links = [&](const std::filesystem::path& folder) {
      std::set<std::uintmax_t> counts;
      for (const auto& e : std::filesystem::directory_iterator(folder)) {
        if (e.path().filename() != "state.bin") {
          counts.insert(e.hard_link_count());
        }
      }
      return counts;
    };
    const auto stoppedAt = [&](const std::string& at) {
      const StopSource stop;
      SlideSearch s = windowed(false);
      s.stop = stop.token();
      bool asked = false;
      s.onLog = [&](LogLevel, const std::string& line) {
        if (!asked && line.find(at) != std::string::npos) {
          asked = true;
          stop.request(StopKind::Pause);
        }
      };
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
      CHECK(asked);
      CHECK(s.outcome == SlideOutcome::Stopped);
      CHECK(s.saved);
    };
    stoppedAt("Carried on the saved search in ");
    CHECK(stateMagic(window) == "BTSLSV08");
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(window, st, true));
    CHECK(st.source.toFree);
    CHECK(st.source.searchKey == folderKey(full));
    CHECK(st.source.depth[0] == st.side[0].depth);
    CHECK(st.source.depth[1] == st.side[1].depth);
    CHECK(st.side[0].carriedFrom + st.side[1].carriedFrom == 0);
    CHECK(st.side[0].wall.empty());
    CHECK(links(window) == std::set<std::uintmax_t>{2});
    stoppedAt(kIsDeleted);
    CHECK_FALSE(std::filesystem::exists(full));
    CHECK(stateMagic(window) == "BTSLSV03");
    REQUIRE(sliding::detail::readState(window, st, true));
    CHECK_FALSE(st.source.toFree);
    CHECK(links(window) == std::set<std::uintmax_t>{1});
    // and on to the path, every level read
    SlideSearch rest = windowed(false);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
    REQUIRE(path.has_value());
    CHECK(rest.resumed);
    checkGridPath(g, *path);
    CHECK_FALSE(rest.freed.has_value());
    CHECK(std::filesystem::is_empty(dir));
  }
  {
    INFO("the window in ranked keys: pocket board 1132 in Efficiency mode");
    bool made = false;
    const GridBoard g = pocketBoard(1132, made);
    REQUIRE(made);
    const auto mode = [&](bool keep) {
      SlideSearch s = efficiencySearch(3, dir, true);
      s.keepSaved = keep;
      return s;
    };
    REQUIRE_FALSE(searchName(g.puz, g.pr(), *g.start, mode(true)).relaxed);
    REQUIRE(searchName(g.puz, g.pr(), *g.start, mode(true)).rankedKeys);
    const std::filesystem::path fullFolder = fullSavedAt(g, 3, 2, dir);
    const FreedRun r = freedRun(g, fullFolder, dir, nas, true, false, mode);
    CHECK(r.cuts == std::array<unsigned int, 2>{1, 1});
    CHECK_FALSE(r.atMeeting);
    CHECK(r.made[0] + r.made[1] == 3);
    // its state while the saved search is still to be deleted
    const std::filesystem::path full = fullSavedAt(g, 3, 2, dir);
    SlideSearch once = mode(false);
    once.maxDepth = 2;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, once).has_value());
    CHECK(once.outcome == SlideOutcome::Stopped);
    CHECK(once.rankedKeys);
    CHECK_FALSE(once.relaxedSearch);
    const std::filesystem::path window = dir / searchName(g.puz, g.pr(), *g.start, once).folder;
    CHECK(stateMagic(window) == "BTSLSV08");
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(window, st, true));
    CHECK(st.source.toFree);
    CHECK(st.source.searchKey == folderKey(full));
    CHECK(st.side[0].carriedFrom + st.side[1].carriedFrom == 0);
    CHECK(std::filesystem::exists(full));
  }
  std::filesystem::remove_all(dir);
}

namespace {

// Free Disk and Continue (SlideSettings::freeDisk; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage
// 2): what the switch makes of a small disk (SlideSettings::pretendDiskBytes, which its check
// takes to hold the work folder's files), stopped before anything is changed.
enum class SwitchRoomIs : std::uint8_t {
  Refused,  // no room even with what the cut frees: refused, nothing changed
  Cut,      // room once what the cut frees is gone: stopped at the cut's first step
  Beside,   // room beside the saved search: the switch as built
};

// A switch Free Disk and Continue may cut for: the work folder (and an
// offload folder) put back as they were before each try; the search of the
// switch on a small disk of so many bytes (0: the disk's own), its reserve
// none; and that search run on the start.
struct FreeDiskCase {
  std::function<void()> fresh;
  std::function<SlideSearch(std::uint64_t)> make;
  std::function<void(SlideSearch&)> find;
};

// What the switch of `f` makes of a disk of `disk` bytes, stopped at the
// cut's first step or, with room beside, at once after the switch (at the
// saved search's `depth`).
SwitchRoomIs switchRoomOn(const FreeDiskCase& f, std::uint64_t disk, unsigned int depth) {
  f.fresh();
  const StopSource stop;
  SlideSearch s = f.make(disk);
  s.stop = stop.token();
  s.maxDepth = depth;
  bool checked = false;
  s.onCutStep = [&](SlideCutStep step) {
    if (step == SlideCutStep::Checked) {
      checked = true;
      stop.request(StopKind::Pause);
    }
  };
  f.find(s);
  INFO("a disk of " << disk << " bytes: " << s.error);
  CHECK(s.cutFrom.empty());
  if (s.fromSavedRefused) {
    CHECK(s.error.find(", even with its disk freed: ") != std::string::npos);
    return SwitchRoomIs::Refused;
  }
  CHECK(s.outcome == SlideOutcome::Stopped);
  CHECK(s.saved);
  CHECK(s.convertedFrom.empty() == checked);
  return checked ? SwitchRoomIs::Cut : SwitchRoomIs::Beside;
}

// The smallest disk the switch of `f` goes on on (cutting first), and the
// smallest it has room on beside the saved search: by the rule the two
// differ by what the cut frees, exactly.
struct SwitchDisks {
  std::uint64_t cut = 0;
  std::uint64_t beside = 0;
};

SwitchDisks switchDisks(const FreeDiskCase& f, unsigned int depth) {
  std::uint64_t most = std::uint64_t{1} << 16;
  while (switchRoomOn(f, most, depth) != SwitchRoomIs::Beside) {
    most *= 2;
    REQUIRE(most < (std::uint64_t{1} << 40));
  }
  // (a disk of 0 bytes is the disk's own: from 1 on)
  const auto least = [&](SwitchRoomIs at) {
    std::uint64_t lo = 1;
    std::uint64_t hi = most;
    while (lo < hi) {
      const std::uint64_t mid = lo + ((hi - lo) / 2);
      const SwitchRoomIs is = switchRoomOn(f, mid, depth);
      if (is == at || is == SwitchRoomIs::Beside) {
        hi = mid;
      } else {
        lo = mid + 1;
      }
    }
    return hi;
  };
  SwitchDisks out;
  out.cut = least(SwitchRoomIs::Cut);
  out.beside = least(SwitchRoomIs::Beside);
  return out;
}

// FreeCase's search made with Free Disk and Continue on a disk of `disk`
// bytes: as the relaxed puzzle's, or (`relaxed` false) the ranked window.
SlideSearch freeDiskMode(const std::filesystem::path& work, std::uint64_t disk,
                         bool relaxed = true) {
  SlideSearch s = FreeCase::mode(work, false);
  if (!relaxed) {
    s.relaxed = false;
  }
  s.freeDisk = true;
  s.pretendDiskBytes = disk;
  s.diskReserve = 0;
  return s;
}

FreeDiskCase freeDiskCaseOf(const FreeCase& c, bool relaxed) {
  FreeDiskCase f;
  f.fresh = [&c]() { c.fresh(); };
  f.make = [&c, relaxed](std::uint64_t disk) { return freeDiskMode(c.dir, disk, relaxed); };
  f.find = [&c](SlideSearch& s) {
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
  };
  return f;
}

// FreeCase's search `s` run in `work`, with the levels it made, as
// FreeCase::sameEnd takes it.
FreeCase::Ran ranIn(const FreeCase& c, SlideSearch s) {
  FreeCase::Ran out;
  LevelSizes sizes;
  sizes.watch(s);
  CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
  s.onLevel = nullptr;
  out.levels = sizes.lines;
  out.search = std::move(s);
  return out;
}

// FreeCase's search switched to the ranked window (no relaxed puzzle) with
// room, the saved search kept: what the ranked switch with Free Disk and
// Continue goes on to.
FreeCase::Ran rankedWithRoom(const FreeCase& c) {
  c.fresh();
  SlideSearch s = FreeCase::mode(c.dir, true);
  s.relaxed = false;
  FreeCase::Ran out = ranIn(c, std::move(s));
  REQUIRE(out.search.outcome == SlideOutcome::Met);
  REQUIRE(out.search.meeting.has_value());
  REQUIRE_FALSE(out.search.relaxedSearch);
  return out;
}

// FreeCase's search to the ranked window, the saved search not kept.
SlideSearch rankedMode(const std::filesystem::path& work) {
  SlideSearch s = FreeCase::mode(work, false);
  s.relaxed = false;
  return s;
}

// The search ended where `ref` did (FreeCase::sameEnd, of another switch):
// the same meeting, as much visited, its levels after `before` those of
// `ref`, and nothing left in `work`.
void sameEndAs(const FreeCase::Ran& last, const FreeCase::Ran& ref,
               std::vector<std::string> before, const std::filesystem::path& work) {
  CHECK(last.search.outcome == SlideOutcome::Met);
  REQUIRE(last.search.meeting.has_value());
  REQUIRE(ref.search.meeting.has_value());
  CHECK(last.search.meeting->fromStart == ref.search.meeting->fromStart);
  CHECK(last.search.meeting->fromGoal == ref.search.meeting->fromGoal);
  CHECK(last.search.visited == ref.search.visited);
  before.insert(before.end(), last.levels.begin(), last.levels.end());
  CHECK(before == ref.levels);
  CHECK(std::filesystem::is_empty(work));
}

// The files of a cut saved search's own folder its state names: state.bin
// and the levels there (an offload folder's are its own).
std::set<std::string> namedFiles(const std::filesystem::path& folder) {
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  REQUIRE(st.cutForSwitch);
  std::set<std::string> out{"state.bin"};
  for (const sliding::detail::SavedSide& s : st.side) {
    for (const std::string* name : {&s.prev, &s.cur}) {
      if (!name->empty()) {
        out.insert(*name);
      }
    }
    for (std::size_t k = 0; k < s.stored.size(); k++) {
      if (k >= s.storedAt.size() || s.storedAt[k] == 0) {
        out.insert(s.stored[k].second);
      }
    }
  }
  return out;
}

// The names of the files in a folder.
std::set<std::string> fileNames(const std::filesystem::path& folder) {
  std::set<std::string> out;
  for (const auto& e : std::filesystem::directory_iterator(folder)) {
    out.insert(e.path().filename().string());
  }
  return out;
}

// Two searches' first levels found the same in the levels taken along.
void sameWall(const std::vector<SlideWallRepeats>& a, const std::vector<SlideWallRepeats>& b) {
  REQUIRE(a.size() == b.size());
  for (std::size_t i = 0; i < a.size(); i++) {
    CHECK(a[i].goalEnd == b[i].goalEnd);
    CHECK(a[i].cut == b[i].cut);
    CHECK(a[i].guard == b[i].guard);
    REQUIRE(a[i].levels.size() == b[i].levels.size());
    for (std::size_t j = 0; j < a[i].levels.size(); j++) {
      CHECK(a[i].levels[j].level == b[i].levels[j].level);
      CHECK(a[i].levels[j].twoWay == b[i].levels[j].twoWay);
      CHECK(a[i].levels[j].oneWay == b[i].levels[j].oneWay);
      CHECK(a[i].levels[j].inLevel == b[i].levels[j].inLevel);
    }
  }
}

}  // namespace

// Free Disk and Continue (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 2) on
// the deep cell board's saved search, 3 + 3 moves deep, switched as the
// relaxed puzzle's, on small disks (SlideSettings::pretendDiskBytes: the
// work folder's files on it), each tried from the saved search as it was:
//  - from the smallest disk the switch has room on beside the saved search
//    up, it is the switch as built: nothing deleted first;
//  - below that, down to that disk less what the switch never reads of the
//    saved search (its visited sets, the levels below those it takes),
//    the switch as built has no room: the saved search is cut (its state
//    written again naming only the levels the switch takes, BTSLSV10,
//    before anything is deleted; then the rest deleted), and the switch
//    made from it goes on to the levels, wall and meeting of the switch with
//    room, and to a path as short, the oracle's meeting;
//  - a byte smaller: refused, every file as it was;
//  - with the option off, the small disk is not looked at: the switch as
//    built.
// The two disks differ by the bytes the cut frees, exactly: what is freed
// is counted once.
TEST_CASE("sliding: Free Disk and Continue cuts the saved search where the switch has no room "
          "beside it, and goes on as the switch with room",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk");
  const FreeCase c(scratch.path());
  const SwitchDisks disks = switchDisks(freeDiskCaseOf(c, true), 6);
  INFO("cut from a disk of " << disks.cut << " bytes, room beside from " << disks.beside);
  REQUIRE(disks.cut < disks.beside);
  const std::filesystem::path full = c.fullIn(c.dir);

  {
    INFO("a byte too small even with the cut");
    c.fresh();
    const std::map<std::string, FileSnapshot> was = snapshot(full);
    SlideSearch s = freeDiskMode(c.dir, disks.cut - 1);
    bool stepped = false;
    s.onCutStep = [&](SlideCutStep) { stepped = true; };
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    INFO(s.error);
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK(s.fromSavedRefused);
    CHECK(s.savedUnread);
    CHECK_FALSE(stepped);
    CHECK(s.error.starts_with("The saved search could not be carried on with a window of levels, "
                              "even with its disk freed: the switch needs about "));
    CHECK(s.error.ends_with(" of the saved search's files that the switch never reads deleted. "
                            "Nothing is deleted: it is kept as it is."));
    CHECK(s.cutFrom.empty());
    CHECK(s.cutFreedBytes == 0);
    CHECK(foldersIn(c.dir) == std::set<std::string>{c.fullName});
    CHECK(snapshot(full) == was);
  }
  {
    INFO("the option off: the small disk is not looked at");
    c.fresh();
    SlideSearch s = FreeCase::mode(c.dir, false);
    s.pretendDiskBytes = disks.cut - 1;
    s.diskReserve = 0;
    bool stepped = false;
    s.onCutStep = [&](SlideCutStep) { stepped = true; };
    const FreeCase::Ran ran = ranIn(c, std::move(s));
    c.sameEnd(ran, {}, c.dir);
    CHECK_FALSE(stepped);
    CHECK(ran.search.cutFrom.empty());
  }

  // the smallest disk it goes on on: cut, then switched
  c.fresh();
  const std::map<std::string, FileSnapshot> before = snapshot(full);
  REQUIRE(before.size() > 2);
  SlideSearch s = freeDiskMode(c.dir, disks.cut);
  SlideLog log;
  log.watch(s);
  std::vector<SlideCutStep> steps;
  std::set<std::string> named;
  s.onCutStep = [&](SlideCutStep step) {
    steps.push_back(step);
    if (step == SlideCutStep::Checked) {
      CHECK(snapshot(full) == before);
    } else if (step == SlideCutStep::Written) {
      // the cut state in place, every file still there
      CHECK(stateMagic(full) == "BTSLSV10");
      std::map<std::string, FileSnapshot> now = snapshot(full);
      std::map<std::string, FileSnapshot> was = before;
      now.erase("state.bin");
      was.erase("state.bin");
      CHECK(now == was);
      named = namedFiles(full);
      sliding::detail::SavedSearch st;
      REQUIRE(sliding::detail::readState(full, st, true));
      sliding::detail::SavedSearch whole;
      REQUIRE(sliding::detail::readState(c.aside / c.fullName, whole, true));
      CHECK(st.visitedSets.empty());
      CHECK(st.goalVisitedSets.empty());
      CHECK(st.visited == whole.visited);
      CHECK(st.side[0].depth == whole.side[0].depth);
      CHECK(st.side[1].depth == whole.side[1].depth);
      CHECK(sliding::detail::savedText(st).find("; cut for a switch to newest moves only") !=
            std::string::npos);
    } else if (step == SlideCutStep::Deleted) {
      CHECK(fileNames(full) == named);
    }
  };
  const FreeCase::Ran ran = ranIn(c, std::move(s));
  INFO(ran.search.error);
  c.sameEnd(ran, {}, c.dir);
  sameWall(ran.search.wallRepeats, c.kept.wallRepeats);
  REQUIRE(steps.size() >= 4);
  CHECK(steps[0] == SlideCutStep::Checked);
  CHECK(steps[1] == SlideCutStep::Written);
  CHECK(steps.back() == SlideCutStep::Deleted);
  // what it deleted: the files the cut state does not name, their bytes
  // the difference of the two disks
  std::uint64_t gone = 0;
  std::size_t files = 0;
  for (const auto& [name, file] : before) {
    if (!named.contains(name)) {
      gone += file.size;
      files++;
    }
  }
  CHECK(files >= 1);
  CHECK(static_cast<std::size_t>(std::ranges::count(steps, SlideCutStep::Deleting)) == files);
  CHECK(ran.search.cutFrom == full.string());
  CHECK(ran.search.cutFreedBytes == gone);
  CHECK(disks.beside - disks.cut == gone);
  CHECK(log.says("The disk has no room for the switch beside the saved search in " +
                 full.string()));
  CHECK(log.says(" is cut for the switch: its state names only the "));
  CHECK(ran.search.boardWindowWhy.empty());
  // and the rest of it deleted by the search made, once it no longer needed it
  REQUIRE(ran.search.freed.has_value());
  CHECK(ran.search.freed->deleted);
  // the oracle's meeting at those cuts
  {
    SlideCarriedAsk ask;
    ask.limit = 4000000;
    ask.fewest = false;
    ask.cuts.push_back({3, 3});
    const SlideCarriedCheck oracle =
        checkSlideCarriedOn(c.g.puz, c.g.pr(), *c.g.start, nestedSearch(3), ask);
    REQUIRE(oracle.checked);
    REQUIRE(oracle.runs.size() == 1);
    REQUIRE(oracle.runs[0].met.has_value());
    REQUIRE(ran.search.meeting.has_value());
    CHECK(*oracle.runs[0].met == ran.search.meeting->fromStart + ran.search.meeting->fromGoal);
  }
  // to a path as long as the switch with room makes
  const auto pathOf = [&](SlideSearch p) {
    c.fresh();
    p.meetingOnly = false;
    const std::optional<Separation> path = findSlidePath(c.g.puz, c.g.pr(), *c.g.start, p);
    REQUIRE(path.has_value());
    checkGridPath(c.g, *path);
    return path->getMoves();
  };
  const unsigned int roomy = pathOf(FreeCase::mode(c.dir, false));
  SlideSearch cutToPath = freeDiskMode(c.dir, disks.cut);
  bool cutOnTheWay = false;
  cutToPath.onCutStep = [&](SlideCutStep step) {
    cutOnTheWay = cutOnTheWay || step == SlideCutStep::Written;
  };
  const unsigned int cutMoves = pathOf(std::move(cutToPath));
  CHECK(cutMoves == roomy);
  CHECK(cutOnTheWay);
  CHECK(std::filesystem::is_empty(c.dir));
}

// Free Disk and Continue cut short at each of its steps (docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, stage 2: checked, the cut state written, the files
// it does not name deleted one by one, all deleted), on the disk the switch
// goes on on only with the cut. The switch to the ranked window, which takes
// three levels an end: the cut deletes the first level of each end and the
// visited set, so a stop can come between two deletions.
//  - a pause or an abort there: before the cut state is written nothing is
//    changed; after it the saved search is the cut one, as far as it got,
//    and the switch was not begun. Either way one search is there, which a
//    run without the option and without the small disk carries on to the
//    meeting of that switch with room (a cut search is taken up by the
//    switch whatever the option says, and goes on at the deletion or the
//    switch). A run that would carry the cut search on as it was (no
//    switch) is refused, the cut search as it was;
//  - a kill there (the work folder copied as the step is told): the same
//    from the copy.
// A cut state cut short in its file is not read.
TEST_CASE("sliding: Free Disk and Continue stopped or killed at each step leaves one search that "
          "Continue carries on",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk_stops");
  const FreeCase c(scratch.path());
  const FreeCase::Ran own = rankedWithRoom(c);
  const SwitchDisks disks = switchDisks(freeDiskCaseOf(c, false), 6);
  REQUIRE(disks.cut < disks.beside);
  const std::filesystem::path full = c.fullIn(c.dir);
  struct Point {
    const char* what;
    SlideCutStep step;
    int nth;
    // the cut state written, and of the files it does not name some or all
    // deleted
    bool cut;
    bool some;
    bool all;
  };
  const std::vector<Point> points = {
      {"checked, nothing changed yet", SlideCutStep::Checked, 1, false, false, false},
      {"the cut state written", SlideCutStep::Written, 1, true, false, false},
      {"the first file about to be deleted", SlideCutStep::Deleting, 1, true, false, false},
      {"a file deleted", SlideCutStep::Deleting, 2, true, true, false},
      {"every file deleted", SlideCutStep::Deleted, 1, true, true, true},
  };
  // the files as they are after a stop at a point (the saved search's own
  // folder): what it had, less what was deleted
  const auto heldAfter = [&](const Point& point, const std::set<std::string>& was) {
    const std::set<std::string> now = fileNames(full);
    if (!point.cut) {
      CHECK(now == was);
      return;
    }
    const std::set<std::string> named = namedFiles(full);
    CHECK(std::ranges::includes(was, now));
    CHECK(std::ranges::includes(now, named));
    CHECK((now.size() < was.size()) == point.some);
    CHECK((now == named) == point.all);
  };
  for (const Point& point : points) {
    for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
      const bool abort = kind == StopKind::Abort;
      INFO(point.what << ": " << (abort ? "an abort" : "a pause"));
      c.fresh();
      const std::map<std::string, FileSnapshot> before = snapshot(full);
      std::set<std::string> was;
      for (const auto& [name, file] : before) {
        was.insert(name);
      }
      const StopSource stop;
      SlideSearch s = freeDiskMode(c.dir, disks.cut, false);
      s.stop = stop.token();
      int seen = 0;
      s.onCutStep = [&](SlideCutStep step) {
        if (step == point.step && ++seen == point.nth) {
          stop.request(kind);
        }
      };
      SlideLog log;
      log.watch(s);
      CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
      REQUIRE(seen >= point.nth);
      CHECK(s.outcome == SlideOutcome::Stopped);
      CHECK(s.saved == !abort);
      CHECK(s.convertedFrom.empty());
      CHECK(foldersIn(c.dir) == std::set<std::string>{c.fullName});
      CHECK(stateMagic(full) == (point.cut ? "BTSLSV10" : "BTSLSV02"));
      if (!point.cut) {
        CHECK(snapshot(full) == before);
      }
      heldAfter(point, was);
      CHECK(s.cutFrom == (point.cut ? full.string() : std::string()));
      CHECK(log.says(point.cut ? " was cut for the switch: it is kept as the cut left it, and the "
                                 "switch is made from it when it is carried on."
                               : " was cut for the switch: nothing of it is changed."));
      if (point.step == SlideCutStep::Written && !abort) {
        // carried on as it was, as the search that keeps every level:
        // refused, the cut search as it was
        const std::map<std::string, FileSnapshot> cut = snapshot(full);
        SlideSearch plain = nestedSearch(3);
        plain.workDir = c.dir.string();
        plain.threads = 2;
        CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, plain).has_value());
        INFO(plain.error);
        CHECK(plain.outcome == SlideOutcome::Disk);
        CHECK(plain.savedUnread);
        CHECK(plain.error.find("it was cut to free its disk for the switch to newest moves only") !=
              std::string::npos);
        CHECK(snapshot(full) == cut);
        // the cut state cut short is not read
        const std::filesystem::path damaged = scratch.path() / "damaged";
        std::filesystem::create_directories(damaged);
        const std::string bytes = bytesOf(full / "state.bin");
        for (const std::size_t keep : {bytes.size() - 1, std::size_t{20}}) {
          std::ofstream(damaged / "state.bin", std::ios::binary | std::ios::trunc)
              << bytes.substr(0, keep);
          sliding::detail::SavedSearch st;
          CHECK_FALSE(sliding::detail::readState(damaged, st, true));
        }
      }
      // carried on: by the switch, without the option or the small disk
      const FreeCase::Ran rest = ranIn(c, rankedMode(c.dir));
      INFO(rest.search.error);
      sameEndAs(rest, own, {}, c.dir);
      CHECK(rest.search.cutFrom == (point.cut ? full.string() : std::string()));
      if (point.cut) {
        CHECK(s.cutFreedBytes + rest.search.cutFreedBytes == disks.beside - disks.cut);
      }
    }
  }

  // killed at each point: the work folder copied as the step is told
  c.fresh();
  std::vector<std::filesystem::path> killed;
  {
    std::map<SlideCutStep, int> seen;
    SlideSearch s = freeDiskMode(c.dir, disks.cut, false);
    s.onCutStep = [&](SlideCutStep step) {
      const int nth = ++seen[step];
      for (const Point& point : points) {
        if (point.step == step && point.nth == nth) {
          killed.push_back(scratch.path() /
                           ("killed-" + std::to_string(killed.size())));
          FreeCase::copy(c.dir, killed.back());
        }
      }
    };
    const FreeCase::Ran ran = ranIn(c, std::move(s));
    sameEndAs(ran, own, {}, c.dir);
  }
  REQUIRE(killed.size() == points.size());
  for (std::size_t k = 0; k < points.size(); k++) {
    INFO("killed: " << points[k].what);
    const std::filesystem::path work = killed[k];
    CHECK(stateMagic(c.fullIn(work)) == (points[k].cut ? "BTSLSV10" : "BTSLSV02"));
    CHECK(foldersIn(work) == std::set<std::string>{c.fullName});
    const FreeCase::Ran rest = ranIn(c, rankedMode(work));
    INFO(rest.search.error);
    sameEndAs(rest, own, {}, work);
    CHECK(rest.search.cutFrom == (points[k].cut ? c.fullIn(work).string() : std::string()));
  }
}

// Free Disk and Continue's way out of the relaxed puzzle's guard
// (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 2): a saved search cut for
// the relaxed switch has no older levels to take along, so where the guard
// finds an arrangement of an end's first level (forced as in the guard's own
// case: walked cell board 4 with one empty cell, thinWall 2), nothing more
// of it is deleted and the run goes on as the board's own window (ranked
// keys) from the levels the cut kept, to the meeting of that window made
// with room from the saved search as it was, and to a path as long; so too
// where the guard refuses in a later run of the search the switch made, with
// keepSaved as without it. A stop as the guard refuses, or as that window is
// begun, ends the run stopped with nothing told of the window or the guard,
// and the next run goes on so. A cut
// that kept too few levels for the relaxed puzzle's wall (cut for the ranked
// window: its three levels an end; the deep cell board) is carried on so as
// well; stopped once that window is made, it is carried on as it is by a
// later run asked for the relaxed puzzle.
TEST_CASE("sliding: Free Disk and Continue goes on as the board's own window where the relaxed "
          "switch from a cut search cannot",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk_guard");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path aside = scratch.path() / "aside";
  {
    INFO("the guard: walked cell board 4");
    const GridBoard g = walkedCellBoard(4, 8);
    const SavedCut cut = savedCut(g, 3, 9, dir);
    REQUIRE(cut.cuts == std::array<unsigned int, 2>{5, 4});
    FreeCase::copy(dir, aside);
    const auto fresh = [&]() { FreeCase::copy(aside, dir); };
    const auto find = [&](SlideSearch& s) {
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    };
    // the board's own window with room, from the saved search as it was
    fresh();
    SlideSearch own = efficiencySearch(3, dir, true);
    own.relaxed = false;
    own.parts = 1;
    own.meetingOnly = true;
    find(own);
    REQUIRE(own.outcome == SlideOutcome::Met);
    REQUIRE(own.meeting.has_value());
    REQUIRE_FALSE(own.relaxedSearch);

    FreeDiskCase f;
    f.fresh = fresh;
    f.make = [&](std::uint64_t disk) {
      SlideSearch s = efficiencySearch(3, dir, true);
      s.keepSaved = false;
      s.freeDisk = true;
      s.pretendDiskBytes = disk;
      s.diskReserve = 0;
      s.parts = 1;
      s.thinWall = 2;
      s.meetingOnly = true;
      return s;
    };
    f.find = find;
    const SwitchDisks disks = switchDisks(f, 9);
    REQUIRE(disks.cut < disks.beside);

    fresh();
    SlideSearch s = f.make(disks.cut);
    SlideLog log;
    log.watch(s);
    find(s);
    INFO(s.error);
    CHECK(s.outcome == SlideOutcome::Met);
    CHECK_FALSE(s.fromSavedRefused);
    CHECK_FALSE(s.relaxedSearch);
    CHECK(s.cutFrom == cut.fullFolder.string());
    CHECK(s.cutFreedBytes == disks.beside - disks.cut);
    CHECK(s.boardWindowWhy.starts_with("the first level made as the relaxed puzzle's found 1 "
                                       "arrangement of the first level it made at the goal end in "
                                       "level 2 of that search"));
    CHECK(log.says(", and the saved search it was made from, cut to free its disk, is kept as the "
                   "cut left it: it cannot take more levels along, so it is carried on as the "
                   "board's own search with a window of levels, not as the relaxed puzzle's."));
    CHECK(log.says("The relaxed puzzle's search could not be carried on from the saved search in " +
                   cut.fullFolder.string() + ", which was cut to free its disk: "));
    CHECK_FALSE(log.says("--slide-wall-extra"));
    REQUIRE(s.meeting.has_value());
    CHECK(s.meeting->fromStart == own.meeting->fromStart);
    CHECK(s.meeting->fromGoal == own.meeting->fromGoal);
    CHECK(s.visited == own.visited);
    // (its ends met before each had made a level: the cut search stays for
    // the path, as a search made from a saved one keeps it)
    CHECK(foldersIn(dir) == std::set<std::string>{cut.fullFolder.filename().string()});
    CHECK(stateMagic(cut.fullFolder) == "BTSLSV10");

    // and to the path: the cut search deleted once it is joined
    fresh();
    SlideSearch toPath = f.make(disks.cut);
    toPath.meetingOnly = false;
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, toPath);
    INFO(toPath.error);
    REQUIRE(path.has_value());
    checkGridPath(g, *path);
    CHECK(path->getMoves() == own.meeting->fromStart + own.meeting->fromGoal);
    CHECK_FALSE(toPath.boardWindowWhy.empty());
    CHECK(toPath.cutFrom == cut.fullFolder.string());
    CHECK(std::filesystem::is_empty(dir));

    // the guard in a later run of the search the switch made, the mode
    // alone (no windowFromSaved): the same way on
    fresh();
    SlideSearch first = f.make(disks.cut);
    first.maxDepth = 10;
    find(first);
    INFO(first.error);
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    CHECK(first.boardWindowWhy.empty());
    REQUIRE(foldersIn(dir).size() == 2);
    SlideSearch mode = efficiencySearch(3, dir, false);
    mode.keepSaved = false;
    mode.parts = 1;
    mode.thinWall = 2;
    mode.meetingOnly = true;
    find(mode);
    INFO(mode.error);
    CHECK(mode.outcome == SlideOutcome::Met);
    CHECK_FALSE(mode.fromSavedRefused);
    CHECK(mode.boardWindowWhy.starts_with("the first level made as the relaxed puzzle's found 1 "));
    CHECK(mode.cutFrom == cut.fullFolder.string());
    REQUIRE(mode.meeting.has_value());
    CHECK(mode.meeting->fromStart == own.meeting->fromStart);
    CHECK(mode.meeting->fromGoal == own.meeting->fromGoal);
    CHECK(mode.visited == own.visited);

    // so too where the runs ask to keep the saved search (keepSaved), which
    // keeps no cut one: the switch made from it names it all the same, so
    // the guard in the later run knows where the search came from
    // (LevelSearch::sourceCut) and goes on as the board's own window, never
    // advising more levels that the cut search does not have
    fresh();
    {
      const StopSource stop;
      SlideSearch cutOnly = f.make(disks.cut);
      cutOnly.stop = stop.token();
      cutOnly.onCutStep = [&](SlideCutStep step) {
        if (step == SlideCutStep::Deleted) {
          stop.request(StopKind::Pause);
        }
      };
      find(cutOnly);
      REQUIRE(cutOnly.outcome == SlideOutcome::Stopped);
      REQUIRE(stateMagic(cut.fullFolder) == "BTSLSV10");
    }
    SlideSearch kept = efficiencySearch(3, dir, true);
    kept.parts = 1;
    kept.thinWall = 2;
    kept.meetingOnly = true;
    kept.maxDepth = 10;
    find(kept);
    INFO(kept.error);
    REQUIRE(kept.outcome == SlideOutcome::Stopped);
    CHECK(kept.cutFrom == cut.fullFolder.string());
    REQUIRE(foldersIn(dir).size() == 2);
    SlideSearch keptLater = efficiencySearch(3, dir, false);
    keptLater.parts = 1;
    keptLater.thinWall = 2;
    keptLater.meetingOnly = true;
    SlideLog keptLog;
    keptLog.watch(keptLater);
    find(keptLater);
    INFO(keptLater.error);
    CHECK(keptLater.outcome == SlideOutcome::Met);
    CHECK_FALSE(keptLater.fromSavedRefused);
    CHECK(keptLater.boardWindowWhy.starts_with(
        "the first level made as the relaxed puzzle's found 1 "));
    CHECK(keptLater.cutFrom == cut.fullFolder.string());
    CHECK(keptLater.wallRepeats.empty());
    CHECK_FALSE(keptLog.says("--slide-wall-extra"));
    REQUIRE(keptLater.meeting.has_value());
    CHECK(keptLater.meeting->fromStart == own.meeting->fromStart);
    CHECK(keptLater.meeting->fromGoal == own.meeting->fromGoal);

    // A stop asked for as the guard refuses, before the board's own window
    // is begun: the run is stopped, with nothing told of that window or of
    // the refused switch (nor what the refused level found again), the cut
    // search as the cut left it; the next run goes on as the board's window.
    fresh();
    {
      const StopSource stop;
      SlideSearch stopped = f.make(disks.cut);
      stopped.stop = stop.token();
      stopped.onLog = [&](LogLevel, const std::string& line) {
        if (line.find("it cannot take more levels along") != std::string::npos) {
          stop.request(StopKind::Pause);
        }
      };
      find(stopped);
      INFO(stopped.error);
      CHECK(stopped.outcome == SlideOutcome::Stopped);
      CHECK(stopped.saved);
      CHECK(stopped.boardWindowWhy.empty());
      CHECK(stopped.error.empty());
      CHECK_FALSE(stopped.fromSavedRefused);
      CHECK(stopped.wallRepeats.empty());
      CHECK(stopped.cutFrom == cut.fullFolder.string());
      CHECK(foldersIn(dir) == std::set<std::string>{cut.fullFolder.filename().string()});
      CHECK(stateMagic(cut.fullFolder) == "BTSLSV10");
    }
    // ... and as the board's own window is begun: nothing of it made, nothing
    // told of it, nor what the relaxed switch's refused level found again
    {
      const StopSource stop;
      SlideSearch begun = f.make(disks.cut);
      begun.stop = stop.token();
      begun.onLog = [&](LogLevel, const std::string& line) {
        if (line.starts_with("The relaxed puzzle's search could not be carried on from the saved "
                             "search in ")) {
          stop.request(StopKind::Pause);
        }
      };
      find(begun);
      INFO(begun.error);
      CHECK(begun.outcome == SlideOutcome::Stopped);
      CHECK(begun.boardWindowWhy.empty());
      CHECK_FALSE(begun.fromSavedRefused);
      CHECK(begun.wallRepeats.empty());
      CHECK(foldersIn(dir) == std::set<std::string>{cut.fullFolder.filename().string()});
      CHECK(stateMagic(cut.fullFolder) == "BTSLSV10");
    }
    SlideSearch onAfter = f.make(disks.cut);
    find(onAfter);
    INFO(onAfter.error);
    CHECK(onAfter.outcome == SlideOutcome::Met);
    CHECK(onAfter.boardWindowWhy.starts_with(
        "the first level made as the relaxed puzzle's found 1 "));
    REQUIRE(onAfter.meeting.has_value());
    CHECK(onAfter.meeting->fromStart == own.meeting->fromStart);
    CHECK(onAfter.meeting->fromGoal == own.meeting->fromGoal);
  }
  {
    INFO("cut for the ranked window: too few levels for the relaxed puzzle's wall");
    const FreeCase c(scratch.path() / "deep");
    const FreeCase::Ran own = rankedWithRoom(c);
    const SwitchDisks disks = switchDisks(freeDiskCaseOf(c, false), 6);
    REQUIRE(disks.cut < disks.beside);
    c.fresh();
    const StopSource stop;
    SlideSearch ranked = freeDiskMode(c.dir, disks.cut, false);
    ranked.stop = stop.token();
    ranked.onCutStep = [&](SlideCutStep step) {
      if (step == SlideCutStep::Deleted) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, ranked).has_value());
    REQUIRE(ranked.outcome == SlideOutcome::Stopped);
    REQUIRE(stateMagic(c.fullIn(c.dir)) == "BTSLSV10");
    const std::filesystem::path cutAside = scratch.path() / "deep-cut";
    FreeCase::copy(c.dir, cutAside);
    // asked for the relaxed puzzle, without the option
    SlideSearch relaxed = FreeCase::mode(c.dir, false);
    SlideLog log;
    log.watch(relaxed);
    const FreeCase::Ran rest = ranIn(c, std::move(relaxed));
    INFO(rest.search.error);
    sameEndAs(rest, own, {}, c.dir);
    CHECK_FALSE(rest.search.relaxedSearch);
    CHECK(rest.search.cutFrom == c.fullIn(c.dir).string());
    CHECK(rest.search.boardWindowWhy.starts_with(
        "the relaxed puzzle's switch takes levels that the cut did not keep ("));
    CHECK(log.says("The saved search could not be carried on as the relaxed puzzle's search: "));
    CHECK(log.says("The relaxed puzzle's search could not be carried on from the saved search in "));

    // stopped once that window is made: a later run asked for the relaxed
    // puzzle carries it on as it is
    FreeCase::copy(cutAside, c.dir);
    SlideSearch stopped = FreeCase::mode(c.dir, false);
    stopped.maxDepth = 6;
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, stopped).has_value());
    INFO(stopped.error);
    REQUIRE(stopped.outcome == SlideOutcome::Stopped);
    CHECK_FALSE(stopped.boardWindowWhy.empty());
    CHECK(foldersIn(c.dir).size() == 2);
    SlideSearch later = FreeCase::mode(c.dir, false);
    SlideLog laterLog;
    laterLog.watch(later);
    const FreeCase::Ran carried = ranIn(c, std::move(later));
    INFO(carried.search.error);
    sameEndAs(carried, own, {}, c.dir);
    CHECK(laterLog.says("not as the relaxed puzzle's: it is carried on as it is."));
    CHECK(carried.search.boardWindowWhy.empty());
  }
}

// Free Disk and Continue with the saved search's older levels in an offload
// folder (decision 0050; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 2):
// the deep cell board's, its first level of each end moved there, switched
// to the ranked window (its three newest levels an end). The cut deletes
// those levels there with the visited sets here, counted as freed (the
// folder on the same disk), and keeps the folder named in the cut state
// (BTSLSV10) for the levels it still has there; the search goes on to the
// meeting of that switch with room, and the saved search, its offload
// folder with it, goes once it is no longer needed.
TEST_CASE("sliding: Free Disk and Continue deletes the levels the switch never reads in the "
          "offload folder too",
          "[sliding][cells][window][carry][offload][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk_offload");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path nas = scratch.path() / "nas";
  const std::filesystem::path aside = scratch.path() / "aside";
  const std::filesystem::path nasAside = scratch.path() / "nas-aside";
  const GridBoard g = deepCellBoard(10);
  const std::filesystem::path full = fullSavedAt(g, 3, 6, dir, nas);
  const std::filesystem::path away = std::filesystem::absolute(nas / full.filename());
  FreeCase::copy(dir, aside);
  FreeCase::copy(nas, nasAside);
  const auto fresh = [&]() {
    FreeCase::copy(aside, dir);
    FreeCase::copy(nasAside, nas);
  };
  const auto ranked = [&](bool keep) {
    SlideSearch s = FreeCase::mode(dir, keep);
    s.relaxed = false;
    return s;
  };
  const auto find = [&](SlideSearch& s) {
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  };
  // with room
  fresh();
  SlideSearch own = ranked(true);
  find(own);
  REQUIRE(own.outcome == SlideOutcome::Met);
  REQUIRE(own.meeting.has_value());

  FreeDiskCase f;
  f.fresh = fresh;
  f.make = [&](std::uint64_t disk) {
    SlideSearch s = ranked(false);
    s.freeDisk = true;
    s.pretendDiskBytes = disk;
    s.diskReserve = 0;
    return s;
  };
  f.find = find;
  const SwitchDisks disks = switchDisks(f, 6);
  REQUIRE(disks.cut < disks.beside);

  fresh();
  const std::map<std::string, FileSnapshot> here = snapshot(full);
  const std::map<std::string, FileSnapshot> there = snapshot(away);
  REQUIRE(there.size() >= 2);
  const StopSource stop;
  SlideSearch s = f.make(disks.cut);
  s.stop = stop.token();
  s.onCutStep = [&](SlideCutStep step) {
    if (step == SlideCutStep::Deleted) {
      stop.request(StopKind::Pause);
    }
  };
  find(s);
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  CHECK(stateMagic(full) == "BTSLSV10");
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(full, st, true));
  CHECK(st.offloadDirs == std::vector<std::string>{away.string()});
  // the levels it names there stay, the others went
  std::set<std::string> namedThere;
  for (const sliding::detail::SavedSide& side : st.side) {
    REQUIRE(side.storedAt.size() == side.stored.size());
    for (std::size_t k = 0; k < side.stored.size(); k++) {
      CHECK(side.stored[k].first + 3 >= side.depth + 1);
      if (side.storedAt[k] == 1) {
        namedThere.insert(side.stored[k].second);
      }
    }
  }
  CHECK(fileNames(away) == namedThere);
  CHECK(fileNames(full) == namedFiles(full));
  std::uint64_t gone = 0;
  std::size_t goneThere = 0;
  for (const auto& [name, file] : here) {
    gone += fileNames(full).contains(name) ? 0 : file.size;
  }
  for (const auto& [name, file] : there) {
    if (!namedThere.contains(name)) {
      gone += file.size;
      goneThere++;
    }
  }
  CHECK(goneThere >= 2);
  CHECK(s.cutFreedBytes == gone);
  CHECK(disks.beside - disks.cut == gone);
  // carried on: to the meeting with room, the saved search and its folder
  // there gone
  SlideSearch rest = ranked(false);
  find(rest);
  INFO(rest.error);
  CHECK(rest.outcome == SlideOutcome::Met);
  REQUIRE(rest.meeting.has_value());
  CHECK(rest.meeting->fromStart == own.meeting->fromStart);
  CHECK(rest.meeting->fromGoal == own.meeting->fromGoal);
  CHECK(rest.visited == own.visited);
  CHECK(std::filesystem::is_empty(dir));
  CHECK_FALSE(std::filesystem::exists(away));
}

// Free Disk and Continue for the linked window (docs/PLAN_FINISHED/SLIDE-
// SWITCH-PLAN.md, stage 2): a search with a window of 3 made from the saved
// search that keeps every level (settled heart board 284, 7 moves deep),
// its levels linked, so the switch writes nothing and its room is the first
// level's. The cut deletes the visited sets and the levels below the
// window's; the window's files are linked to those the cut keeps; the path
// is the one the switch with room makes, and nothing is left.
TEST_CASE("sliding: Free Disk and Continue cuts for the linked window too",
          "[sliding][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk_linked");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path aside = scratch.path() / "aside";
  const GridBoard g = settledHeartBoard(284);
  const std::filesystem::path full = fullSavedAt(g, 3, 7, dir);
  FreeCase::copy(dir, aside);
  const auto fresh = [&]() { FreeCase::copy(aside, dir); };
  const auto windowed = [&](bool keep) {
    SlideSearch s = nestedSearch(3);
    s.threads = 3;
    s.window = 3;
    s.windowFromSaved = true;
    s.keepSaved = keep;
    s.workDir = dir.string();
    return s;
  };
  const auto pathOf = [&](SlideSearch& s) {
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
    INFO(s.error);
    REQUIRE(path.has_value());
    checkGridPath(g, *path);
    return path->getMoves();
  };
  fresh();
  SlideSearch roomy = windowed(true);
  const unsigned int moves = pathOf(roomy);

  FreeDiskCase f;
  f.fresh = fresh;
  f.make = [&](std::uint64_t disk) {
    SlideSearch s = windowed(false);
    s.freeDisk = true;
    s.pretendDiskBytes = disk;
    s.diskReserve = 0;
    return s;
  };
  f.find = [&](SlideSearch& s) { (void)findSlidePath(g.puz, g.pr(), *g.start, s); };
  const SwitchDisks disks = switchDisks(f, 7);
  REQUIRE(disks.cut < disks.beside);

  fresh();
  const std::map<std::string, FileSnapshot> before = snapshot(full);
  const StopSource stop;
  SlideSearch s = f.make(disks.cut);
  s.stop = stop.token();
  // stopped once the switch is made: the window's files linked to the kept
  s.onLog = [&](LogLevel, const std::string& line) {
    if (line.starts_with("Carried on the saved search in ")) {
      stop.request(StopKind::Pause);
    }
  };
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  INFO(s.error);
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  CHECK(s.cutFrom == full.string());
  CHECK(stateMagic(full) == "BTSLSV10");
  const std::set<std::string> named = namedFiles(full);
  CHECK(fileNames(full) == named);
  std::uint64_t gone = 0;
  for (const auto& [name, file] : before) {
    gone += named.contains(name) ? 0 : file.size;
  }
  CHECK(s.cutFreedBytes == gone);
  CHECK(disks.beside - disks.cut == gone);
  const std::filesystem::path window = dir / searchName(g.puz, g.pr(), *g.start, windowed(false)).folder;
  for (const auto& e : std::filesystem::directory_iterator(window)) {
    if (e.path().filename() != "state.bin") {
      CHECK(e.hard_link_count() == 2);
      CHECK(named.contains(e.path().filename().string()));
    }
  }
  // carried on to the path, the cut search deleted on the way
  SlideSearch rest = windowed(false);
  CHECK(pathOf(rest) == moves);
  CHECK(rest.resumed);
  CHECK(std::filesystem::is_empty(dir));
}

// A saved search cut for the switch is taken up before a full one
// (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 2): the deep cell board's
// search in the board's own keys cut for the relaxed switch and stopped,
// then the same start's full search saved in ranked keys beside it, which
// the relaxed switch would take first were nothing cut (decision 0053). Asked
// for the relaxed puzzle again, the run carries the cut one on, to the
// meeting of the switch with room, and leaves the ranked one as it was.
TEST_CASE("sliding: a saved search cut for the switch is taken up before a full one",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk_first");
  const FreeCase c(scratch.path());
  const SwitchDisks disks = switchDisks(freeDiskCaseOf(c, true), 6);
  REQUIRE(disks.cut < disks.beside);
  c.fresh();
  const std::filesystem::path full = c.fullIn(c.dir);
  {
    const StopSource stop;
    SlideSearch s = freeDiskMode(c.dir, disks.cut);
    s.stop = stop.token();
    s.onCutStep = [&](SlideCutStep step) {
      if (step == SlideCutStep::Deleted) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(stateMagic(full) == "BTSLSV10");
  }
  SlideSearch ranked = nestedSearch(3);
  ranked.ranked = true;
  ranked.workDir = c.dir.string();
  ranked.maxDepth = 6;
  ranked.threads = 2;
  CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, ranked).has_value());
  REQUIRE(ranked.outcome == SlideOutcome::Stopped);
  REQUIRE(ranked.rankedKeys);
  const std::filesystem::path rankedFolder =
      c.dir / searchName(c.g.puz, c.g.pr(), *c.g.start, ranked).folder;
  REQUIRE(rankedFolder != full);
  const std::map<std::string, FileSnapshot> rankedWas = snapshot(rankedFolder);
  const FreeCase::Ran rest = ranIn(c, FreeCase::mode(c.dir, false));
  INFO(rest.search.error);
  CHECK(rest.search.outcome == SlideOutcome::Met);
  CHECK(rest.search.cutFrom == full.string());
  CHECK(rest.search.convertedFrom == full.string());
  REQUIRE(rest.search.meeting.has_value());
  CHECK(rest.search.meeting->fromStart == c.kept.meeting->fromStart);
  CHECK(rest.search.meeting->fromGoal == c.kept.meeting->fromGoal);
  CHECK(rest.search.visited == c.kept.visited);
  CHECK(rest.levels == c.levels);
  CHECK(foldersIn(c.dir) == std::set<std::string>{rankedFolder.filename().string()});
  CHECK(snapshot(rankedFolder) == rankedWas);
}

#ifndef _WIN32

// Free Disk and Continue on a disk that fails (docs/PLAN_FINISHED/SLIDE-
// SWITCH-PLAN.md, stage 2), the switch to the ranked window as in the
// stops' case: the saved search's folder made read-only as the check is
// over (the cut state cannot be written: refused, nothing changed),
// as the cut state is written or a file is deleted (the files cannot be
// deleted, and without them the switch has no room: refused, the saved
// search the cut one, as far as it got); and, the cut whole and the switch
// made, a disk that fails in the first level (the search made is saved
// before it, the cut search beside it).
// Each time one search is there, which Continue, the disk writable again,
// carries on to the meeting of that switch with room.
TEST_CASE("sliding: Free Disk and Continue on a failing disk leaves one search that Continue "
          "carries on",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreedisk_failing");
  const FreeCase c(scratch.path());
  const FreeCase::Ran own = rankedWithRoom(c);
  const SwitchDisks disks = switchDisks(freeDiskCaseOf(c, false), 6);
  REQUIRE(disks.cut < disks.beside);
  const std::filesystem::path full = c.fullIn(c.dir);
  struct Writable {
    std::filesystem::path dir;
    ~Writable() {
      std::error_code ec;
      std::filesystem::permissions(dir, std::filesystem::perms::owner_all, ec);
    }
  };
  const auto readOnly = [](const std::filesystem::path& folder) {
    std::filesystem::permissions(folder, std::filesystem::perms::owner_read |
                                             std::filesystem::perms::owner_exec);
  };
  // (a user the permissions do not hold: nothing to try)
  {
    c.fresh();
    const Writable again{full};
    readOnly(full);
    if (std::ofstream(full / "probe").good()) {
      WARN("a folder without write permission could be written to: not tried");
      return;
    }
  }
  struct Point {
    const char* what;
    SlideCutStep step;
    int nth;
    bool cut;
  };
  for (const Point& point : {Point{"as the check is over", SlideCutStep::Checked, 1, false},
                             Point{"as the cut state is written", SlideCutStep::Written, 1, true},
                             Point{"with a file deleted", SlideCutStep::Deleting, 2, true}}) {
    INFO(point.what);
    c.fresh();
    const std::map<std::string, FileSnapshot> before = snapshot(full);
    std::uint64_t freed = 0;
    {
      const Writable again{full};
      SlideSearch s = freeDiskMode(c.dir, disks.cut, false);
      int seen = 0;
      s.onCutStep = [&](SlideCutStep step) {
        if (step == point.step && ++seen == point.nth) {
          readOnly(full);
        }
      };
      CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
      INFO(s.error);
      CHECK(s.outcome == SlideOutcome::Disk);
      CHECK(s.fromSavedRefused);
      CHECK(s.savedUnread);
      if (point.cut) {
        CHECK(s.error.find(" was cut to free its disk for the switch, but ") != std::string::npos);
        CHECK(s.error.ends_with("and the switch has no room without them. It is kept as the "
                                "cut left it: only the switch carries it on, which deletes them "
                                "first."));
        CHECK(s.cutFrom == full.string());
        freed = s.cutFreedBytes;
      } else {
        CHECK(s.error.find(" could not be cut to free its disk for the switch: ") !=
              std::string::npos);
        CHECK(s.error.ends_with("Nothing is deleted: it is kept as it is."));
        CHECK(s.cutFrom.empty());
      }
    }
    CHECK(foldersIn(c.dir) == std::set<std::string>{c.fullName});
    CHECK(stateMagic(full) == (point.cut ? "BTSLSV10" : "BTSLSV02"));
    if (!point.cut) {
      CHECK(snapshot(full) == before);
    }
    // the disk writable again: the option on (the cut made now, or what it
    // does not name deleted now)
    const FreeCase::Ran rest = ranIn(c, freeDiskMode(c.dir, disks.cut, false));
    INFO(rest.search.error);
    sameEndAs(rest, own, {}, c.dir);
    CHECK(rest.search.cutFrom == full.string());
    CHECK(freed + rest.search.cutFreedBytes == disks.beside - disks.cut);
  }
  {
    // (the ranked switch writes its levels again past the tests' failing
    // disk, which the relaxed one's writing counts: the first write that
    // fails is the first level's)
    INFO("the cut whole and the switch made, a disk that fails in the first level");
    c.fresh();
    SlideSearch s = freeDiskMode(c.dir, disks.cut, false);
    s.failWriteAt = 1;
    // (every set a file, so that the level's first write is the disk's)
    s.memoryBytes = 1;
    CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, s).has_value());
    INFO(s.error);
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK_FALSE(s.fromSavedRefused);
    CHECK(s.saved);
    CHECK(s.cutFrom == full.string());
    CHECK(s.error.find("Could not write the search's files in ") != std::string::npos);
    CHECK(foldersIn(c.dir).size() == 2);
    CHECK(stateMagic(full) == "BTSLSV10");
    CHECK(fileNames(full) == namedFiles(full));
    const FreeCase::Ran rest = ranIn(c, rankedMode(c.dir));
    INFO(rest.search.error);
    sameEndAs(rest, own, {}, c.dir);
    CHECK(rest.search.cutFreedBytes == 0);
  }
}

#endif

namespace {

// The full search of `g` (every level kept, from both ends, levels in files)
// on a small disk of `disk` bytes (SlideSettings::pretendDiskBytes, its
// reserve none), in `dir` emptied first, run until it ends or stops.
SlideSearch smallDiskFull(const GridBoard& g, const std::filesystem::path& dir,
                          std::uint64_t disk) {
  std::filesystem::remove_all(dir);
  SlideSearch full = nestedSearch(3);
  full.workDir = dir.string();
  full.threads = 2;
  full.memoryLevelBytes = 1;
  full.pretendDiskBytes = disk;
  full.diskReserve = 0;
  (void)findSlidePath(g.puz, g.pr(), *g.start, full);
  return full;
}

// The full search of `g` stopped for the small disk with its stop telling
// what `enough` asks (each end deep enough for the switches), in `dir`: the
// disk found by doubling from a disk it stops on too soon, then halving
// between that and one it does not stop on.
struct StoppedFull {
  std::uint64_t disk = 0;
  SlideSearch search;
};

StoppedFull stoppedFull(const GridBoard& g, const std::filesystem::path& dir,
                        const std::function<bool(const SlideDiskStop&)>& enough) {
  const auto tells = [&](const SlideSearch& s) {
    return s.outcome == SlideOutcome::Disk && s.saved && s.diskStop.has_value() &&
           enough(*s.diskStop);
  };
  std::uint64_t lo = 1;
  std::uint64_t hi = std::uint64_t{1} << 12;
  for (;;) {
    SlideSearch s = smallDiskFull(g, dir, hi);
    if (tells(s)) {
      return StoppedFull{hi, std::move(s)};
    }
    if (s.outcome != SlideOutcome::Disk) {
      break;
    }
    lo = hi;
    hi *= 2;
    REQUIRE(hi < (std::uint64_t{1} << 32));
  }
  while (hi - lo > 1) {
    const std::uint64_t mid = lo + ((hi - lo) / 2);
    SlideSearch s = smallDiskFull(g, dir, mid);
    if (tells(s)) {
      return StoppedFull{mid, std::move(s)};
    }
    (s.outcome == SlideOutcome::Disk ? lo : hi) = mid;
  }
  FAIL("no disk stops the full search with Free Disk and Continue told");
  return {};
}

// What freeDiskOffers tells of the saved search the full search `full`
// stopped with, on a small disk of `disk` bytes.
SlideDiskStop offersOn(const GridBoard& g, const SlideSearch& full, std::uint64_t disk) {
  SlideSearch on;
  static_cast<SlideSettings&>(on) = full;
  on.grid = full.grid;
  on.diskReserve = full.diskReserve;
  on.copySavedLevels = full.copySavedLevels;
  on.pretendDiskBytes = disk;
  SlideDiskStop stop;
  freeDiskOffers(g.puz, g.pr(), *g.start, on, stop);
  return stop;
}

// What Continue's plan of the switch `s` says Free Disk and Continue would
// do (slideCarryPlan, as sliding.resumeAdvice asks it).
SlideFreeDisk planned(const Puzzle& puz, const Problem& pr, const Assembly& start,
                      const SlideSearch& s) {
  const SlideCarryPlan plan = slideCarryPlan(puz, pr, start, s);
  REQUIRE(plan.carryOn != SlideCarryOn::None);
  REQUIRE(plan.freeDisk.has_value());
  return *plan.freeDisk;
}

SlideFreeDisk planned(const GridBoard& g, const SlideSearch& s) {
  return planned(g.puz, g.pr(), *g.start, s);
}

void sameFreeDisk(const SlideFreeDisk& a, const SlideFreeDisk& b) {
  CHECK(a.helps == b.helps);
  CHECK(a.cuts == b.cuts);
  CHECK(a.freesBytes == b.freesBytes);
  CHECK(a.needBytes == b.needBytes);
  CHECK(a.roomBytes == b.roomBytes);
  CHECK(a.window == b.window);
}

// The stop's offer `told` (of the full search stopped on `stopped`) is the
// switch's own room: by the offers on every disk (`offer`: Continue's plan
// of the switch made on that disk), from the
// smallest disk the switch goes on on (`cut`; a byte smaller, no room, the
// room a byte short) to the smallest it has room on beside the saved search
// (`beside`; a byte smaller, cut first), the two apart by what the cut
// frees, exactly; and the switch itself (switchRoomOn, from the saved
// search `depth` moves deep) refused, cut and made as built on those disks.
void offerIsTheSwitch(const SlideFreeDisk& told, std::uint64_t stopped,
                      const std::function<SlideFreeDisk(std::uint64_t)>& offer,
                      const FreeDiskCase& f, unsigned int depth) {
  sameFreeDisk(told, offer(stopped));
  CHECK(told.helps == (told.needBytes <= told.roomBytes));
  // (the least disk with `is`, the offers alone: nothing is searched)
  const auto least = [&](const std::function<bool(const SlideFreeDisk&)>& is) {
    std::uint64_t lo = 1;
    std::uint64_t hi = std::uint64_t{1} << 16;
    while (!is(offer(hi))) {
      hi *= 2;
      REQUIRE(hi < (std::uint64_t{1} << 40));
    }
    while (lo < hi) {
      const std::uint64_t mid = lo + ((hi - lo) / 2);
      if (is(offer(mid))) {
        hi = mid;
      } else {
        lo = mid + 1;
      }
    }
    return hi;
  };
  const std::uint64_t cut = least([](const SlideFreeDisk& o) { return o.helps; });
  const std::uint64_t beside = least([](const SlideFreeDisk& o) { return !o.cuts; });
  INFO("helps from a disk of " << cut << " bytes, room beside from " << beside);
  REQUIRE(cut < beside);
  const SlideFreeDisk atCut = offer(cut);
  CHECK(atCut.cuts);
  CHECK(atCut.roomBytes == atCut.needBytes);
  CHECK(atCut.freesBytes == told.freesBytes);
  CHECK(atCut.needBytes == told.needBytes);
  const SlideFreeDisk short1 = offer(cut - 1);
  CHECK_FALSE(short1.helps);
  CHECK(short1.cuts);
  CHECK(short1.roomBytes + 1 == short1.needBytes);
  CHECK(offer(beside).helps);
  CHECK(offer(beside - 1).cuts);
  CHECK(beside - cut == told.freesBytes);
  CHECK(told.helps == (stopped >= cut));
  CHECK(told.cuts == (stopped < beside));
  // the switch itself on those disks
  CHECK(switchRoomOn(f, cut - 1, depth) == SwitchRoomIs::Refused);
  CHECK(switchRoomOn(f, cut, depth) == SwitchRoomIs::Cut);
  CHECK(switchRoomOn(f, beside - 1, depth) == SwitchRoomIs::Cut);
  CHECK(switchRoomOn(f, beside, depth) == SwitchRoomIs::Beside);
}

}  // namespace

// The disk stop tells Free Disk and Continue (docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, stage 3): a full search with nested slides from both
// ends stopped by a small disk, saved, says in its SlideDiskStop what each
// switch would do (freeDisk, keeping the board's puzzle: here the window
// linked to its files; freeDiskRelaxed, the relaxed puzzle's switch, its
// levels written again), by the switch's own room check: on that disk and
// on any other, the switch is refused, cut first or made beside the saved
// search exactly where the offer says (offerIsTheSwitch). sliding.resumeAdvice's
// plan (SlideCarryPlan::freeDisk) tells the same. On a board with no relaxed
// puzzle only freeDisk is told (the linked window, which writes nothing);
// a search with a window of levels, and one with no nested slides, tell
// neither.
TEST_CASE("sliding: the disk stop of a search that keeps every level tells Free Disk and Continue",
          "[sliding][cells][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidefreedisk_told");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path aside = scratch.path() / "aside";
  const auto fresh = [&]() { FreeCase::copy(aside, dir); };
  const auto switchOf = [&](bool relaxed) {
    return [&dir, relaxed](std::uint64_t disk) {
      SlideSearch s = efficiencySearch(3, dir, true);
      s.keepSaved = false;
      // (the window of the board's own puzzle in the saved search's keys)
      s.ranked = relaxed;
      s.relaxed = relaxed;
      s.freeDisk = true;
      s.pretendDiskBytes = disk;
      s.diskReserve = 0;
      return s;
    };
  };
  {
    INFO("the deep cell board: both switches");
    const GridBoard g = deepCellBoard(10);
    const StoppedFull stopped = stoppedFull(g, dir, [](const SlideDiskStop& d) {
      return d.freeDisk.has_value() && d.freeDiskRelaxed.has_value();
    });
    const SlideSearch& full = stopped.search;
    REQUIRE(full.diskStop.has_value());
    const SlideDiskStop& stop = *full.diskStop;
    CHECK_FALSE(stop.byLimit);
    FreeCase::copy(dir, aside);
    const std::filesystem::path saved = dir / searchName(g.puz, g.pr(), *g.start, full).folder;
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(saved, st, true));
    const unsigned int depth = st.side[0].depth + st.side[1].depth;
    INFO("stopped on a disk of " << stopped.disk << " bytes, " << depth << " moves deep");
    // (nothing written by the offers)
    const std::map<std::string, FileSnapshot> before = snapshot(saved);
    sameFreeDisk(*stop.freeDisk, *offersOn(g, full, stopped.disk).freeDisk);
    sameFreeDisk(*stop.freeDiskRelaxed, *offersOn(g, full, stopped.disk).freeDiskRelaxed);
    CHECK(snapshot(saved) == before);
    CHECK(foldersIn(dir) == std::set<std::string>{saved.filename().string()});
    // the relaxed switch writes its levels again, the linked one nothing
    CHECK(stop.freeDiskRelaxed->needBytes > stop.freeDisk->needBytes);
    // (on a grid both keep Efficiency mode's window: a full search's is 4)
    CHECK(stop.freeDisk->window == kSlideEfficiencyWindow);
    CHECK(stop.freeDiskRelaxed->window == kSlideEfficiencyWindow);
    for (const bool relaxed : {false, true}) {
      INFO((relaxed ? "the relaxed puzzle's switch" : "the linked window"));
      FreeDiskCase f;
      f.fresh = fresh;
      f.make = switchOf(relaxed);
      f.find = [&g](SlideSearch& s) { (void)findSlidePath(g.puz, g.pr(), *g.start, s); };
      fresh();
      offerIsTheSwitch(relaxed ? *stop.freeDiskRelaxed : *stop.freeDisk, stopped.disk,
                       [&](std::uint64_t disk) { return planned(g, f.make(disk)); }, f, depth);
    }
    // (Continue's plans of the switches, sliding.resumeAdvice's, are the
    // offers on each disk: offerIsTheSwitch's `offer`)
    fresh();
    CHECK(slideCarryPlan(g.puz, g.pr(), *g.start, switchOf(true)(stopped.disk)).carryOn ==
          SlideCarryOn::Relaxed);
    CHECK(slideCarryPlan(g.puz, g.pr(), *g.start, switchOf(false)(stopped.disk)).carryOn ==
          SlideCarryOn::Linked);
    // a search with a window of levels stopped for the disk tells neither
    // (it has nothing to switch to), nor one with no nested slides
    for (const bool nested : {true, false}) {
      INFO((nested ? "a window of levels" : "no nested slides"));
      // (the largest of the disks tried that stops it)
      SlideSearch other;
      for (std::uint64_t disk = stopped.disk * 4; disk > 1 && !other.diskStop; disk /= 2) {
        std::filesystem::remove_all(dir);
        other = nested ? efficiencySearch(3, dir, false) : nestedSearch(3);
        other.nested = nested;
        other.workDir = dir.string();
        other.memoryLevelBytes = 1;
        other.pretendDiskBytes = disk;
        other.diskReserve = 0;
        (void)findSlidePath(g.puz, g.pr(), *g.start, other);
      }
      REQUIRE(other.outcome == SlideOutcome::Disk);
      REQUIRE(other.saved);
      REQUIRE(other.diskStop.has_value());
      CHECK_FALSE(other.diskStop->freeDisk.has_value());
      CHECK_FALSE(other.diskStop->freeDiskRelaxed.has_value());
    }
  }
  {
    INFO("a board with no relaxed puzzle: the linked window alone");
    const GridBoard g = settledHeartBoard(284);
    const StoppedFull stopped =
        stoppedFull(g, dir, [](const SlideDiskStop& d) { return d.freeDisk.has_value(); });
    const SlideSearch& full = stopped.search;
    const SlideDiskStop& stop = *full.diskStop;
    CHECK_FALSE(stop.freeDiskRelaxed.has_value());
    FreeCase::copy(dir, aside);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(dir / searchName(g.puz, g.pr(), *g.start, full).folder, st,
                                       true));
    const unsigned int depth = st.side[0].depth + st.side[1].depth;
    FreeDiskCase f;
    f.fresh = fresh;
    f.make = switchOf(false);
    f.find = [&g](SlideSearch& s) { (void)findSlidePath(g.puz, g.pr(), *g.start, s); };
    fresh();
    CHECK_FALSE(offersOn(g, full, stopped.disk).freeDiskRelaxed.has_value());
    offerIsTheSwitch(*stop.freeDisk, stopped.disk,
                     [&](std::uint64_t disk) { return planned(g, f.make(disk)); }, f, depth);
  }
}

// The same through a solve (SolveSession::slideDiskStop, what solve.status
// sends): a solve on the deep cell board stopped by a small disk is paused
// with its stop telling both switches, as freeDiskOffers tells them of its
// saved search with the solve's settings, and Continue's plan in
// Efficiency mode (pendingCarryPlan, sliding.resumeAdvice) tells the
// relaxed one alike. Continue with Free Disk and Continue then goes on.
TEST_CASE("sliding session: a solve paused at a disk stop tells Free Disk and Continue",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_session_freedisk_told");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = deepCellBoard(10);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  o.sliding.memoryBytes = 1;
  // a disk whose stop tells both, found by halving between one the solve
  // stops on too soon and one it does not stop on: the search's reserve (a
  // solve's searches have kSlideSaveReserve) and some more
  std::optional<SlideDiskStop> stop;
  std::uint64_t lo = 0;
  std::uint64_t hi = std::uint64_t{1} << 14;
  while (!stop) {
    REQUIRE(hi - lo > 1);
    const std::uint64_t more = lo + ((hi - lo) / 2);
    std::filesystem::remove_all(dir);
    pr.removeAllSolutions();
    o.sliding.pretendDiskBytes = kSlideSaveReserve + more;
    SolveSession s(g.puz, pr, o);
    REQUIRE(s.start().has_value());
    s.wait();
    if (s.state() != SolveState::Paused) {
      hi = more;
      continue;
    }
    const std::optional<SlideDiskStop> now = s.slideDiskStop();
    REQUIRE(now.has_value());
    if (now->freeDisk && now->freeDiskRelaxed) {
      stop = now;
    } else {
      s.abort();
      lo = more;
    }
  }
  REQUIRE(pr.getPending().size() == 1);
  SlideSearch settings = slideSearchFor(o.sliding, 3);
  SlideDiskStop again;
  freeDiskOffers(g.puz, pr, pr.getPending().front().assembly, settings, again);
  REQUIRE(again.freeDisk.has_value());
  REQUIRE(again.freeDiskRelaxed.has_value());
  sameFreeDisk(*stop->freeDisk, *again.freeDisk);
  sameFreeDisk(*stop->freeDiskRelaxed, *again.freeDiskRelaxed);
  const SlideCarryPlan plan = pendingCarryPlan(g.puz, pr, o.sliding);
  CHECK(plan.carryOn == SlideCarryOn::Relaxed);
  REQUIRE(plan.freeDisk.has_value());
  sameFreeDisk(*plan.freeDisk, *stop->freeDiskRelaxed);
  // the paused search is still the one that keeps every level
  CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::Full);
  // On this disk the relaxed switch lacks room even with the cut: Continue
  // with Free Disk and Continue is refused, nothing deleted, still paused.
  // On a disk larger by the room it lacks, it cuts the paused search and
  // goes on, as the stop said.
  const SlideFreeDisk& relaxed = *stop->freeDiskRelaxed;
  REQUIRE_FALSE(relaxed.helps);
  CHECK(relaxed.cuts);
  REQUIRE(relaxed.needBytes > relaxed.roomBytes);
  SolveOptions free = o;
  free.sliding.efficiency = true;
  free.sliding.windowFromSaved = true;
  free.sliding.freeDisk = true;
  {
    SolveSession s(g.puz, pr, free);
    REQUIRE(s.resume().has_value());
    s.wait();
    CHECK(s.state() == SolveState::Paused);
    CHECK(s.note().find("even with its disk freed") != std::string::npos);
    CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::Full);
    CHECK(pr.getPending().size() == 1);
  }
  free.sliding.pretendDiskBytes += relaxed.needBytes - relaxed.roomBytes;
  SolveSession s(g.puz, pr, free);
  REQUIRE(s.resume().has_value());
  s.wait();
  INFO(s.note());
  CHECK(s.note().find("To free disk for the switch to newest moves only, ") != std::string::npos);
  if (s.state() == SolveState::Finished) {
    CHECK(pr.getNumberOfSavedSolutions() == 1);
  } else {
    // (stopped for the disk again, further on: the search made from it)
    CHECK(s.state() == SolveState::Paused);
    CHECK(pendingSavedAs(g.puz, pr, free.sliding) != SlideSavedAs::Full);
  }
}

namespace {

// A full search (no optimized paths) with nested slides from both ends, its
// levels in files in `dir`, on a disk of `disk` bytes (0: the disk's own).
SlideSearch fullSearchIn(const std::filesystem::path& dir, std::uint64_t disk) {
  SlideSearch s;
  s.nested = true;
  s.workDir = dir.string();
  s.threads = 2;
  s.memoryLevelBytes = 1;
  s.pretendDiskBytes = disk;
  s.diskReserve = 0;
  return s;
}

// Free Disk and Continue of the full search saved in `dir`, keeping its
// puzzle: a window of 4 (kSlideFullWindow) linked to its files.
SlideSearch window4From(const std::filesystem::path& dir, std::uint64_t disk) {
  SlideSearch s = fullSearchIn(dir, disk);
  s.window = kSlideFullWindow;
  s.windowFromSaved = true;
  s.freeDisk = true;
  s.keepSaved = false;
  s.resume = true;
  return s;
}

// A fixture's first start layout, as a solve of its problem finds them,
// that slides to the goal in a full search with nested slides.
Assembly slidingStart(Puzzle& puzzle) {
  Problem& pr = puzzle.getProblem(0);
  (void)prepareForSolving(puzzle, pr);
  const SolveSetup setup =
      solveSetup(puzzle, pr, MatrixOptions{}, SolverType::Classic, SetupFlags{});
  const std::unique_ptr<Assembler> a = makeAssembler(puzzle, pr, setup.solver);
  REQUIRE(a->createMatrix(setup.matrix, StopToken()) == AssemblerError::None);
  std::optional<Assembly> found;
  (void)a->assemble(
      [&](Assembly one) {
        SlideSearch s;
        s.nested = true;
        if (findSlidePath(puzzle, pr, one, s).has_value()) {
          found = std::move(one);
          return false;
        }
        return true;
      },
      SearchOptions{}, StopToken{});
  REQUIRE(found.has_value());
  return *std::move(found);
}

// A fixture whose full search the switch is tried on.
struct FullFixture {
  const char* file;
  // the full search's moves, the relaxed switch plan's stage 8 item 8
  unsigned int moves;
};

// The full search of `start` stopped for a small disk with Free Disk and
// Continue told, its cut freeing something, in `dir` (the search made again
// on that disk): of the disks of a power of two bytes, doubled from 2 until
// the search no longer stops, the one it stops on nearest `depth` moves
// deep. None where no disk does (the search ends first).
std::optional<std::pair<std::uint64_t, SlideSearch>> fullStopped(Puzzle& puz,
                                                                 const Assembly& start,
                                                                 const std::filesystem::path& dir,
                                                                 unsigned int depth) {
  const auto on = [&](std::uint64_t disk) {
    std::filesystem::remove_all(dir);
    SlideSearch s = fullSearchIn(dir, disk);
    (void)findSlidePath(puz, puz.getProblem(0), start, s);
    return s;
  };
  std::uint64_t best = 0;
  unsigned int bestOff = 0;
  for (std::uint64_t disk = 2;; disk *= 2) {
    REQUIRE(disk < (std::uint64_t{1} << 32));
    const SlideSearch s = on(disk);
    if (s.outcome != SlideOutcome::Disk) {
      break;
    }
    if (!s.saved || !s.diskStop || !s.diskStop->freeDisk || s.diskStop->freeDisk->freesBytes == 0) {
      continue;
    }
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(dir / searchName(puz, puz.getProblem(0), start, s).folder,
                                       st, true));
    const unsigned int at = st.side[0].depth + st.side[1].depth;
    const unsigned int off = at > depth ? at - depth : depth - at;
    if (best == 0 || off < bestOff) {
      best = disk;
      bestOff = off;
    }
  }
  if (best == 0) {
    return std::nullopt;
  }
  return std::make_pair(best, on(best));
}

}  // namespace

// The full search's switch (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 4,
// answer 4): the disk stop of a full search (no optimized paths) with nested
// slides from both ends offers Free Disk and Continue with a window of 4
// (kSlideFullWindow), its levels linked to the saved search's files, and no
// relaxed switch (the relaxed puzzle is one of optimized paths). On the
// fixtures of the relaxed switch plan's stage 8 item 8: a window of 4 from
// the first move makes the full search's moves with the edge count 0 at
// every level, and where a disk stop tells the switch, the offer is
// Continue's plan of it, and the switch by links goes on to the full
// search's moves, the edge 0 again. On test_sliding_nested, the offer is the
// switch's own room on every disk (offerIsTheSwitch: refused, cut first,
// made beside the saved search).
TEST_CASE("sliding: a full search's disk stop offers the switch with a window of 4",
          "[sliding][window][carry][resume][parallel][slow]") {
  const ScratchDir scratch("slidefreedisk_full");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path aside = scratch.path() / "aside";
  const std::array<FullFixture, 6> fixtures{{{"sliding/slide_layers_blocks.xmpuzzle", 104},
                                             {"sliding/test_sliding_nested.xmpuzzle", 47},
                                             {"sliding/slide_carried_cells.xmpuzzle", 10},
                                             {"sliding/slide_relaxed_heart.xmpuzzle", 3},
                                             // (its first start that slides: the
                                             // fixture's fewest, 2, is another's)
                                             {"sliding/slide_shorter_path.xmpuzzle", 3},
                                             {"sliding/slide_caterpillar.xmpuzzle", 2}}};
  unsigned int switched = 0;
  for (const FullFixture& fx : fixtures) {
    INFO(fx.file);
    Puzzle puz = test::loadFixture(fx.file);
    const Assembly start = slidingStart(puz);
    const Problem& pr = puz.getProblem(0);
    // the full search's moves
    std::filesystem::remove_all(dir);
    SlideSearch full = fullSearchIn(dir, 0);
    const std::optional<Separation> fewest = findSlidePath(puz, pr, start, full);
    REQUIRE(fewest.has_value());
    CHECK(fewest->getMoves() == fx.moves);
    CHECK(full.windowEdgeRepeats == 0);
    // a window of 4 from the first move: the same moves, the edge 0, told
    // after every level
    {
      std::filesystem::remove_all(dir);
      SlideSearch w = fullSearchIn(dir, 0);
      w.window = kSlideFullWindow;
      SlideWindowEdgeProgress edge;
      w.windowEdgeTell = &edge;
      const std::optional<Separation> path = findSlidePath(puz, pr, start, w);
      REQUIRE(path.has_value());
      CHECK(path->getMoves() == fx.moves);
      CHECK(w.windowEdgeRepeats == 0);
      CHECK(edge.window.load() == kSlideFullWindow);
      CHECK(edge.repeats.load() == 0);
    }
    // stopped for the disk: the switch with a window of 4 told
    // (about where the relaxed switch plan's stage 8 switched them: 60 of
    // 104 moves, 24 of 47)
    auto stopped = fullStopped(puz, start, dir, (fx.moves * 3) / 5);
    if (!stopped) {
      // (the search too short for an end with the window's levels)
      CHECK(fx.moves < 47);
      continue;
    }
    const auto& [disk, at] = *stopped;
    const SlideDiskStop& stop = *at.diskStop;
    REQUIRE(stop.freeDisk.has_value());
    CHECK(stop.freeDisk->window == kSlideFullWindow);
    CHECK_FALSE(stop.freeDiskRelaxed.has_value());
    // the offer is Continue's plan of the switch, which links the levels:
    // it writes nothing
    const SlideCarryPlan plan = slideCarryPlan(puz, pr, start, window4From(dir, disk));
    CHECK(plan.carryOn == SlideCarryOn::Linked);
    REQUIRE(plan.freeDisk.has_value());
    sameFreeDisk(*stop.freeDisk, *plan.freeDisk);
    CHECK(plan.freeDisk->window == kSlideFullWindow);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(dir / searchName(puz, pr, start, at).folder, st, true));
    const unsigned int depth = st.side[0].depth + st.side[1].depth;
    INFO("stopped on a disk of " << disk << " bytes, " << depth << " moves deep");
    if (std::string(fx.file) == "sliding/test_sliding_nested.xmpuzzle") {
      FreeCase::copy(dir, aside);
      FreeDiskCase f;
      f.fresh = [&]() { FreeCase::copy(aside, dir); };
      f.make = [&dir](std::uint64_t d) { return window4From(dir, d); };
      f.find = [&](SlideSearch& s) { (void)findSlidePath(puz, pr, start, s); };
      offerIsTheSwitch(
          *stop.freeDisk, disk,
          [&](std::uint64_t d) { return planned(puz, pr, start, window4From(dir, d)); }, f,
          depth);
      f.fresh();
    }
    // the switch with room: by links, to the full search's moves, the edge 0
    SlideSearch w = window4From(dir, 0);
    SlideLog log;
    log.watch(w);
    const std::optional<Separation> path = findSlidePath(puz, pr, start, w);
    REQUIRE(path.has_value());
    CHECK(path->getMoves() == fx.moves);
    CHECK_FALSE(w.convertedFrom.empty());
    CHECK(w.cutFrom.empty());
    CHECK(log.says("linked to its files"));
    CHECK(w.window == kSlideFullWindow);
    CHECK(w.windowEdgeRepeats == 0);
    CHECK_FALSE(log.says("reached the edge of the window"));
    switched++;
  }
  // (at least the two the stage 8 data switched)
  CHECK(switched >= 2);
}

// A window of 4 that sees a repeat at its edge (turningHeartBoard: a move
// takes three to undo, so a one-way move comes back to a level three
// before; decision 0053): the count over the search, told after every level
// (SlideSearch::windowEdgeTell) and once in the log; and through a solve in
// SolveProgress (slideWindow, slideWindowEdge) and the note at its end. A
// solve whose window saw none tells 0 and no note, and one without a window
// tells nothing.
TEST_CASE("sliding: a window of 4 that sees a repeat at its edge tells it",
          "[sliding][cells][window][session][parallel]") {
  const ScratchDir scratch("slide_window_edge");
  GridBoard g = turningHeartBoard();
  {
    SlideSearch four = nestedSearch(3);
    four.window = kSlideFullWindow;
    SlideWindowEdgeProgress edge;
    four.windowEdgeTell = &edge;
    SlideLog log;
    log.watch(four);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, four);
    REQUIRE(path.has_value());
    CHECK(four.windowEdgeRepeats >= 1);
    CHECK(edge.window.load() == kSlideFullWindow);
    CHECK(edge.repeats.load() == four.windowEdgeRepeats);
    CHECK(log.says("reached the edge of the window of 4 levels (its oldest level): the moves "
                   "found are right"));
    // a window of 3 tells nothing of an edge (its oldest level is the only
    // one looked in)
    SlideSearch three = nestedSearch(3);
    three.window = kSlideEfficiencyWindow;
    SlideWindowEdgeProgress none;
    three.windowEdgeTell = &none;
    SlideLog quiet;
    quiet.watch(three);
    REQUIRE(findSlidePath(g.puz, g.pr(), *g.start, three).has_value());
    CHECK(none.window.load() == 0);
    CHECK_FALSE(quiet.says("reached the edge of the window"));
  }
  // through a solve
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = (scratch.path() / "work").string();
  const auto solved = [&](unsigned int window) {
    pr.removeAllSolutions();
    SolveOptions with = o;
    with.sliding.window = window;
    auto s = std::make_unique<SolveSession>(g.puz, pr, with);
    REQUIRE(s->start().has_value());
    s->wait();
    CHECK(s->state() == SolveState::Finished);
    CHECK(pr.getNumberOfSavedSolutions() >= 1);
    return s;
  };
  {
    const auto s = solved(kSlideFullWindow);
    const SolveProgress p = s->progress();
    CHECK(p.slideWindow == kSlideFullWindow);
    CHECK(p.slideWindowEdge >= 1);
    INFO(s->note());
    CHECK(s->note().find("A repeat reached the edge of the window of 4 levels the search keeps (") !=
          std::string::npos);
    CHECK(s->note().find("the moves found are right, but a start with no solution might not have "
                         "ended.") != std::string::npos);
  }
  {
    const auto s = solved(0);
    CHECK(s->progress().slideWindow == 0);
    CHECK(s->note().find("A repeat reached the edge") == std::string::npos);
  }
  {
    INFO("a window of 4 that sees none");
    Puzzle nested = test::loadFixture("sliding/test_sliding_nested.xmpuzzle");
    Problem& np = nested.getProblem(0);
    SolveOptions none = o;
    none.sliding.grid = 0;
    none.sliding.window = kSlideFullWindow;
    none.sliding.workDir = (scratch.path() / "nested").string();
    SolveSession s(nested, np, none);
    REQUIRE(s.start().has_value());
    s.wait();
    CHECK(s.state() == SolveState::Finished);
    CHECK(s.progress().slideWindow == kSlideFullWindow);
    CHECK(s.progress().slideWindowEdge == 0);
    CHECK(s.note().find("A repeat reached the edge") == std::string::npos);
  }
}

#ifndef _WIN32

// A saved search some of whose files cannot be deleted
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b; removeSearchFolder): it is
// no saved search from the first step on (its state renamed, kept beside
// what is left so that the folder is known for what it is), the search
// made from it says what could not be deleted and still names it in its
// state, and tries again when it is next taken up: gone then. Until then
// it is not told as deleted (audit B: SlideFreed::left, with the bytes
// freed so far), and once it is, the bytes are the whole saved search's.
TEST_CASE("sliding: a saved search that cannot be deleted whole is deleted when the search is "
          "next taken up",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_left");
  const FreeCase c(scratch.path());
  c.fresh();
  const std::filesystem::path full = c.fullIn(c.dir);
  {
    const SavedFull was = savedFullIn(full);
    const FreeCase::Ran ran = c.run(FreeCase::mode(c.dir, false), was, c.dir, kNoLongerNeeds);
    REQUIRE(ran.asked);
    REQUIRE(was.now() == FullNow::Whole);
  }
  sliding::detail::SavedSearch made;
  REQUIRE(sliding::detail::readState(c.carried, made, true));
  const unsigned int depth = made.side[0].depth + made.side[1].depth;
  std::uint64_t bytes = 0;
  for (const auto& e : std::filesystem::directory_iterator(full)) {
    bytes += e.file_size();
  }
  const std::uint64_t stateBytes = std::filesystem::file_size(full / "state.bin");
  // a folder in it whose file cannot be deleted
  const std::filesystem::path stuck = full / "stuck";
  std::filesystem::create_directories(stuck);
  std::ofstream(stuck / "file", std::ios::binary) << "held";
  std::filesystem::permissions(stuck, std::filesystem::perms::owner_read |
                                          std::filesystem::perms::owner_exec);
  struct Writable {
    std::filesystem::path dir;
    ~Writable() {
      std::error_code ec;
      std::filesystem::permissions(dir, std::filesystem::perms::owner_all, ec);
    }
  };
  const Writable again{stuck};
  if (std::ofstream(stuck / "probe").good()) {
    // (a user the permissions do not hold: nothing to try)
    WARN("a folder without write permission could be written to: not tried");
    return;
  }

  SlideSearch once = FreeCase::mode(c.dir, false);
  once.maxDepth = depth;
  SlideLog log;
  log.watch(once);
  std::vector<SlideFreed> told;
  once.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
  CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, once).has_value());
  CHECK(once.outcome == SlideOutcome::Stopped);
  CHECK(once.saved);
  // not deleted yet, and not told so: left, with what is freed so far
  REQUIRE(once.freed.has_value());
  CHECK_FALSE(once.freed->deleted);
  CHECK(once.freed->left);
  CHECK(once.freed->why == "1 file of it could not be deleted");
  // (its levels; its state is still there, renamed)
  CHECK(once.freed->bytes == bytes - stateBytes);
  CHECK(told.size() == 1);
  CHECK(log.says("is deleted but for what could not be: 1 file of it could not be deleted (" +
                 bytesText(bytes - stateBytes) + " freed so far). The search tries again as it "
                 "goes on."));
  CHECK_FALSE(log.says(kIsDeleted));
  // no saved search any more, its state kept under its other name beside
  // what is left; the search made still names it, with the bytes the whole
  // of it took
  CHECK(foldersIn(full) == std::set<std::string>{"stuck", std::string(sliding::detail::kStateDeleting)});
  sliding::detail::SavedSearch none;
  CHECK_FALSE(sliding::detail::readState(full, none, true));
  CHECK(savedFolders(c.g.puz, c.g.pr(), c.dir.string()) ==
        std::vector<std::string>{c.carried.string()});
  sliding::detail::SavedSearch after;
  REQUIRE(sliding::detail::readState(c.carried, after, true));
  CHECK(after.source.toFree);
  CHECK(after.source.bytes == bytes);

  // deletable now: gone as the search is taken up, and told as deleted,
  // with the whole saved search's bytes (not those of what was left)
  std::filesystem::permissions(stuck, std::filesystem::perms::owner_all);
  SlideSearch rest = FreeCase::mode(c.dir, false);
  std::vector<SlideFreed> toldRest;
  rest.onFreed = [&](const SlideFreed& f) { toldRest.push_back(f); };
  CHECK_FALSE(findSlidePath(c.g.puz, c.g.pr(), *c.g.start, rest).has_value());
  CHECK(rest.outcome == SlideOutcome::Met);
  CHECK(rest.visited == c.kept.visited);
  REQUIRE(rest.freed.has_value());
  CHECK(rest.freed->deleted);
  CHECK_FALSE(rest.freed->left);
  CHECK(rest.freed->why.empty());
  CHECK(rest.freed->bytes == bytes);
  CHECK(toldRest.size() == 1);
  CHECK(std::filesystem::is_empty(c.dir));
}

// A saved search whose state cannot be read just now, for an error of the
// disk and not for what it holds, or cannot be renamed to begin the
// deletion (audit B): nothing is known of it, or nothing may be touched, so
// nothing of it is deleted, in its folder or in an offload folder; but it is
// not taken for another search either. The search made from it still names
// it and tries again when it is next taken up: deleted then, once the state
// reads. A state that reads and is no state (damaged) stays kept for good
// ("keeps what is no longer that search").
//  - Its state.bin a link that leads back to itself: looking at it fails.
//  - Its state.bin without read permission: it cannot be opened.
//  - Its folder without write permission, its older levels in an offload
//    folder: state.bin cannot be renamed. Deleting on would take the levels
//    in the offload folder and leave a saved search whose state names them.
//    What throws a problem's searches away for good (discardSaved) still
//    deletes whatever it can.
TEST_CASE("sliding: a saved search whose state cannot be read or renamed is left for another time",
          "[sliding][cells][window][carry][offload][resume][parallel]") {
  const ScratchDir scratch("slidefreed_later");
  const GridBoard g = deepCellBoard(10);
  const std::filesystem::path aside = scratch.path() / "aside";
  const std::filesystem::path asideNas = scratch.path() / "aside-nas";
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path nas = scratch.path() / "nas";
  const auto mode = [&] {
    SlideSearch s = efficiencySearch(3, dir, true);
    s.keepSaved = false;
    s.meetingOnly = true;
    return s;
  };
  // the search made, stopped with the save that frees the saved search
  // written; the saved search's older levels in an offload folder
  std::string fullName;
  {
    const std::filesystem::path fullFolder = fullSavedAt(g, 3, 6, dir, nas);
    fullName = fullFolder.filename().string();
    const StopSource stop;
    SlideSearch s = mode();
    s.stop = stop.token();
    s.onLog = [&](LogLevel, const std::string& line) {
      if (line.find(kNoLongerNeeds) != std::string::npos) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(s.saved);
    REQUIRE_FALSE(s.freed.has_value());
    FreeCase::copy(dir, aside);
    FreeCase::copy(nas, asideNas);
  }
  const std::filesystem::path full = dir / fullName;
  const std::filesystem::path away = std::filesystem::absolute(nas / fullName);
  const std::filesystem::path carried = dir / searchName(g.puz, g.pr(), *g.start, mode()).folder;
  const auto fresh = [&] {
    FreeCase::copy(aside, dir);
    FreeCase::copy(asideNas, nas);
  };
  sliding::detail::SavedSearch made;
  REQUIRE(sliding::detail::readState(carried, made, true));
  REQUIRE(made.source.toFree);
  REQUIRE(noLongerNeeds(made));
  const unsigned int depth = made.side[0].depth + made.side[1].depth;
  const std::uint64_t problemKey = sliding::detail::problemKeyOf(g.puz, g.pr());
  // (the search run in one go with the saved search kept: what it visits)
  std::uint64_t visited = 0;
  {
    SlideSearch kept = mode();
    kept.keepSaved = true;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, kept).has_value());
    REQUIRE(kept.outcome == SlideOutcome::Met);
    visited = kept.visited;
  }

  struct Trouble {
    const char* what;
    // makes the trouble in the saved search's folder; false where this
    // system or user cannot have it (nothing tried)
    std::function<bool()> make;
    std::function<void()> mend;
    std::string why;
  };
  const std::vector<Trouble> troubles = {
      {"its state.bin a link that leads back to itself",
       [&] {
         std::filesystem::rename(full / "state.bin", full / "state.real");
         std::error_code ec;
         std::filesystem::create_symlink("state.bin", full / "state.bin", ec);
         return !ec;
       },
       [&] {
         std::filesystem::remove(full / "state.bin");
         std::filesystem::rename(full / "state.real", full / "state.bin");
       },
       "its state.bin could not be read ("},
      {"its state.bin without read permission",
       [&] {
         std::filesystem::permissions(full / "state.bin", std::filesystem::perms::none);
         return !std::ifstream(full / "state.bin", std::ios::binary).good();
       },
       [&] {
         std::filesystem::permissions(full / "state.bin", std::filesystem::perms::owner_read |
                                                              std::filesystem::perms::owner_write);
       },
       "its state.bin could not be read (it could not be opened)"},
      {"its folder without write permission: state.bin cannot be renamed",
       [&] {
         std::filesystem::permissions(full, std::filesystem::perms::owner_read |
                                                std::filesystem::perms::owner_exec);
         return !std::ofstream(full / "probe").good();
       },
       [&] { std::filesystem::permissions(full, std::filesystem::perms::owner_all); },
       "its state.bin could not be renamed, which begins the deletion"},
  };
  for (const Trouble& trouble : troubles) {
    INFO(trouble.what);
    fresh();
    const std::map<std::string, FileSnapshot> wasAway = snapshot(away);
    const std::uint64_t bytes = savedFullIn(full).freeable();
    // (whatever becomes of the case, the scratch folder can be deleted)
    struct Writable {
      std::filesystem::path folder;
      std::filesystem::path state;
      ~Writable() {
        std::error_code ec;
        std::filesystem::permissions(folder, std::filesystem::perms::owner_all, ec);
        std::filesystem::permissions(state, std::filesystem::perms::owner_all, ec);
      }
    };
    const Writable again{full, full / "state.bin"};
    if (!trouble.make()) {
      trouble.mend();
      WARN("not tried here: " << trouble.what);
      continue;
    }
    std::set<std::string> names;
    for (const auto& e : std::filesystem::directory_iterator(full)) {
      names.insert(e.path().filename().string());
    }

    // the deletion itself, asked directly: for another time, nothing touched
    {
      std::vector<std::uint64_t> begun;
      const sliding::detail::SourceFreed freed = sliding::detail::freeSavedSource(
          full, problemKey, made.source, StopToken(),
          [&](std::uint64_t counted) { begun.push_back(counted); });
      CHECK(freed.end == sliding::detail::SourceEnd::Later);
      CHECK(freed.bytes == 0);
      INFO(freed.why);
      CHECK(freed.why.starts_with(trouble.why));
      // (where the bytes were told as the deletion was to begin, they are
      // taken back: it did not)
      CHECK((begun.empty() || begun == std::vector<std::uint64_t>{bytes, 0}));
    }
    // taken up and stopped at once: told once that it is not deleted for
    // now and why, the state still naming it, every file where it was
    const auto unchanged = [&] {
      std::set<std::string> now;
      for (const auto& e : std::filesystem::directory_iterator(full)) {
        now.insert(e.path().filename().string());
      }
      return now == names && snapshot(away) == wasAway;
    };
    CHECK(unchanged());
    for (int run = 0; run < 2; run++) {
      INFO("taken up, run " << run);
      SlideSearch s = mode();
      s.maxDepth = depth + (run == 0 ? 1U : 0U);
      SlideLog log;
      log.watch(s);
      std::vector<SlideFreed> told;
      s.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
      CHECK(s.outcome == SlideOutcome::Stopped);
      CHECK(s.saved);
      REQUIRE(s.freed.has_value());
      CHECK_FALSE(s.freed->deleted);
      CHECK_FALSE(s.freed->left);
      CHECK(s.freed->bytes == 0);
      CHECK(s.freed->folder == full.string());
      CHECK(s.freed->why.starts_with(trouble.why));
      // (once a run, though it was tried at the take-up and at each save)
      CHECK(told.size() == 1);
      CHECK(log.says("but what is in " + full.string() + " is not deleted for now: " +
                     s.freed->why + ". It is left as it is. The search tries again as it goes on."));
      CHECK_FALSE(log.says(kIsDeleted));
      CHECK_FALSE(log.says(". It is kept as it is."));
      sliding::detail::SavedSearch after;
      REQUIRE(sliding::detail::readState(carried, after, true));
      CHECK(after.source.toFree);
      CHECK(after.source.searchKey == made.source.searchKey);
      CHECK(after.source.bytes == 0);
      CHECK(unchanged());
    }
    // mended: deleted as the search is next taken up, with its folder in
    // the offload folder, and told with its bytes
    trouble.mend();
    REQUIRE(savedFullIn(full).freeable() == bytes);
    SlideSearch rest = mode();
    SlideLog log;
    log.watch(rest);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, rest).has_value());
    CHECK(rest.outcome == SlideOutcome::Met);
    CHECK(rest.visited == visited);
    REQUIRE(rest.freed.has_value());
    CHECK(rest.freed->deleted);
    CHECK(rest.freed->bytes == bytes);
    CHECK(log.says("The saved search in " + full.string() + kIsDeleted));
    CHECK(std::filesystem::is_empty(dir));
    CHECK(std::filesystem::is_empty(nas));
  }

  // What throws a problem's saved searches away for good deletes whatever it
  // can, as ever: a state.bin that cannot be renamed does not hold it off.
  {
    INFO("discardSaved with a state.bin that cannot be renamed");
    fresh();
    std::filesystem::permissions(full, std::filesystem::perms::owner_read |
                                           std::filesystem::perms::owner_exec);
    const bool held = !std::ofstream(full / "probe").good();
    if (held) {
      CHECK_FALSE(sliding::detail::removeSearchFolder(full, true));
      CHECK(std::filesystem::exists(away));
      discardSaved(g.puz, g.pr(), dir.string());
      CHECK_FALSE(std::filesystem::exists(away));
      CHECK(std::filesystem::exists(full / "state.bin"));
    } else {
      WARN("a folder without write permission could be written to: not tried");
    }
    std::filesystem::permissions(full, std::filesystem::perms::owner_all);
    discardSaved(g.puz, g.pr(), dir.string());
    CHECK(std::filesystem::is_empty(dir));
  }
  std::filesystem::remove_all(dir);
  std::filesystem::remove_all(nas);
}

#endif

namespace {

// Mini heart 20's saved search 7 moves deep, carried on in Efficiency mode
// as the programs carry it on (the search made deletes it once it no longer
// needs it: no SlideSettings::keepSaved) to its meeting after 14 moves,
// which comes before both ends have made a level, and paused in the half of
// its path whose trace lines begin with `half`. Its meeting is saved, the
// saved search is whole and the meeting's state names it; that state is
// then changed (`change`) into one whose path breaks the search's bound. No
// search found makes such a meeting. What is on the disk then is kept
// aside, for each case to begin from.
struct BrokenBound {
  GridBoard g = miniHeartBoard(20, 4);
  std::filesystem::path dir;
  std::filesystem::path aside;
  // the saved search that keeps every level, and the meeting's folder
  std::filesystem::path fullFolder;
  std::filesystem::path folder;
  // the board's fewest moves
  unsigned int fewest = 0;

  BrokenBound(const std::filesystem::path& scratch, const std::string& half,
              const std::function<void(sliding::detail::SavedSearch&)>& change)
      : dir(scratch / "work"), aside(scratch / "aside") {
    SlideSearch memory = nestedSearch(6);
    const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, memory);
    REQUIRE(whole.has_value());
    fewest = whole->getMoves();
    fullFolder = fullSavedAt(g, 6, 7, dir);
    const SavedFull full = savedFullIn(fullFolder);
    SlideSearch meet = search();
    const StopSource pause;
    meet.stop = pause.token();
    meet.onLevel = [&](const std::string& line) {
      if (line.starts_with(half)) {
        pause.request(StopKind::Pause);
      }
    };
    FreeWatch watch(full, dir / searchName(g.puz, g.pr(), *g.start, meet).folder);
    watch.watch(meet);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, meet).has_value());
    REQUIRE(meet.outcome == SlideOutcome::Stopped);
    REQUIRE(meet.meeting.has_value());
    folder = meet.meeting->saved;
    REQUIRE(folder == watch.carried);
    REQUIRE(stateMagic(folder) == "BTSLSV09");
    REQUIRE(meet.meeting->fromStart + meet.meeting->fromGoal == 14);
    // through the meeting and into the halves the saved search is whole,
    // and the meeting's state names it: nothing deleted, nothing told
    INFO(watch.firstWrong());
    CHECK(watch.wrong.empty());
    CHECK(watch.due + watch.deleted + watch.done == 0);
    CHECK(full.now() == FullNow::Whole);
    CHECK_FALSE(meet.freed.has_value());
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(folder, st, true));
    REQUIRE(st.met);
    CHECK(st.source.toFree);
    CHECK(st.source.searchKey == folderKey(fullFolder));
    CHECK(st.source.bytes == 0);
    change(st);
    REQUIRE(sliding::detail::writeState(folder, st));
    FreeCase::copy(dir, aside);
  }

  [[nodiscard]] SlideSearch search() const {
    SlideSearch s = efficiencySearch(6, dir, true);
    s.keepSaved = false;
    return s;
  }
  void fresh() const { FreeCase::copy(aside, dir); }
  // What the refusal ends with: the meeting kept, and the saved search.
  [[nodiscard]] std::string keptToo() const {
    return ". It is kept as it is, and so is the saved search it was made from, in " +
           fullFolder.string() + ".";
  }

  // The search carried on (`s`) is refused, with an error that begins with
  // `refusal` after the folder's name: the meeting kept as it was, its state
  // still naming the saved search, and that one whole, every file of it.
  void refused(SlideSearch s, const std::string& refusal, unsigned int moves) const {
    const SavedFull full = savedFullIn(fullFolder);
    const std::string was = bytesOf(folder / "state.bin");
    SlideLog log;
    log.watch(s);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    INFO(s.error);
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK(s.savedUnread);
    CHECK_FALSE(s.saved);
    CHECK(s.error.starts_with("The saved search in " + folder.string() +
                              " could not be carried on: " + refusal));
    CHECK(s.error.ends_with(keptToo()));
    CHECK(log.says(s.error));
    CHECK_FALSE(log.says("breaks the bound its moves are held to"));
    CHECK_FALSE(s.freed.has_value());
    CHECK_FALSE(log.says(kNoLongerNeeds));
    CHECK(stateMagic(folder) == "BTSLSV09");
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(folder, st, true));
    CHECK(st.met);
    CHECK(st.side[0].depth + st.side[1].depth == moves);
    CHECK(st.source.toFree);
    CHECK(st.source.bytes == 0);
    // (what the run made of the path joined the state; nothing else changed)
    CHECK(bytesOf(folder / "state.bin").size() >= was.size());
    CHECK(full.now() == FullNow::Whole);
  }

  // The search carried on (`s`) gives a path of the board all the same,
  // with the warning (which holds `what`) and no bound told.
  std::optional<Separation> given(SlideSearch s, const std::string& what) const {
    SlideLog log;
    log.watch(s);
    std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
    INFO(s.error);
    REQUIRE(path.has_value());
    CHECK(s.outcome == SlideOutcome::Found);
    CHECK_FALSE(s.savedUnread);
    CHECK(s.error.empty());
    checkGridPath(g, *path);
    CHECK(path->getMoves() >= fewest);
    CHECK(s.relaxedSearch);
    CHECK(s.relaxedMoves == 0);
    CHECK(s.addedMoves == path->getMoves());
    CHECK(log.says("The search in " + folder.string() +
                   " breaks the bound its moves are held to: " + what));
    CHECK(log.says(". Its state names no saved search it was made from that is still there to go "
                   "back to, so the path found on the board is given all the same, and nothing "
                   "is said of how near the fewest moves it is."));
    CHECK(log.says(", and its path broke the bound its moves are held to: nothing is said of how "
                   "near the fewest moves this path is."));
    CHECK_FALSE(log.says("could not be carried on"));
    CHECK_FALSE(log.says("the board's fewest moves are at least"));
    CHECK_FALSE(std::filesystem::exists(folder));
    return path;
  }
};

}  // namespace

// A carried-on meeting whose path on the board comes to fewer moves than the
// meeting's H breaks C4's bound (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md): the
// search ends refused (SlideOutcome::Disk, savedUnread), with the meeting
// kept in its folder and the saved search it was carried on from as it was,
// never by an assert that would end the program and the user's long run
// with it (stage 6). No search found makes such a meeting, so its state is
// made to say more moves than the search made: mini heart 20, carried on
// from 7 moves, meets after 14 and is paused in its first half; its state
// then says 24.
//
// Run as the programs run it (audit B: the earlier case kept the saved
// search by SlideSettings::keepSaved, which the app never sets, while the
// search had deleted it at its meeting's save and the refusal left nothing
// to go on from): the saved search is held through the halves, so the
// refusal finds it whole, says so, and it can be gone back to: carried on as
// it was, it finds the board's fewest moves. Where it is not there any more
// (deleted by hand here), or the state names none (kept apart as asked),
// nothing is refused: the path found is given, with a warning and no bound.
TEST_CASE("sliding: a carried-on meeting whose path on the board is shorter than its moves is "
          "refused",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarriedshort");
  const BrokenBound c(scratch.path(), "first half: ",
                      [](sliding::detail::SavedSearch& st) { st.side[0].depth += 10; });
  const std::string what =
      "its two ends met after 24 moves, carried on as the relaxed puzzle's from move 7, which "
      "should be no more than the board's fewest, and the path searched on the board through the "
      "arrangement they met at has ";
  {
    INFO("as the programs run it: refused, the saved search as it was");
    c.refused(c.search(), what, 24);
    // and taken up again, refused again the same way: nothing searched
    // twice is lost, nothing deleted
    c.refused(c.search(), what, 24);
    // gone back to: the search that keeps every level, carried on as it
    // was, finds the board's fewest moves
    SlideSearch back = nestedSearch(6);
    back.workDir = c.dir.string();
    back.threads = 2;
    const std::optional<Separation> path = findSlidePath(c.g.puz, c.g.pr(), *c.g.start, back);
    REQUIRE(path.has_value());
    CHECK(back.resumed);
    CHECK(path->getMoves() == c.fewest);
  }
  {
    INFO("the saved search it was made from gone: the path found is given, with a warning");
    c.fresh();
    std::filesystem::remove_all(c.fullFolder);
    SlideSearch s = c.search();
    std::vector<SlideFreed> told;
    s.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
    const std::optional<Separation> path = c.given(s, what);
    CHECK(path->getMoves() < 24);
    CHECK(told.empty());
    CHECK(std::filesystem::is_empty(c.dir));
  }
  {
    INFO("the saved search kept apart, as asked: the state names none, the path is given");
    c.fresh();
    const SavedFull full = savedFullIn(c.fullFolder);
    SlideSearch s = c.search();
    s.keepSaved = true;
    const std::optional<Separation> path = c.given(s, what);
    CHECK(path->getMoves() < 24);
    CHECK(full.now() == FullNow::Whole);
    CHECK(foldersIn(c.dir) == std::set<std::string>{c.fullFolder.filename().string()});
  }
}

// The same of the relaxed puzzle's path replayed on the board (audit B): it
// is a path of the board, so no shorter than H either, and one that is
// breaks C4's bound as the path searched on the board would. Mini heart 20,
// carried on from 7 moves, meets after 14 and is paused in its relaxed
// first half, the path on the board (15 moves) kept in its state; the state
// then says 17 and a path on the board of 18 (the start told four times),
// so that the relaxed puzzle's halves are searched and replayed, to fewer
// than 17. Without the check the shorter path was kept, its moves past H
// counted below 0. Run as the programs run it: refused with the saved
// search as it was; with that one gone, the shorter path given with the
// warning.
TEST_CASE("sliding: a carried-on meeting whose relaxed path replayed on the board is shorter than "
          "its moves is refused",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarriedreplay");
  const BrokenBound c(scratch.path(), "first half in the relaxed puzzle: ",
                      [](sliding::detail::SavedSearch& st) {
                        REQUIRE(st.boardPath.size() == 16);
                        st.side[0].depth += 3;
                        st.boardPath.insert(st.boardPath.begin(), 3, st.boardPath.front());
                      });
  const std::string what =
      "its two ends met after 17 moves, carried on as the relaxed puzzle's from move 7, which "
      "should be no more than the board's fewest, and the relaxed puzzle's path replayed on the "
      "board has ";
  {
    INFO("as the programs run it: refused, the saved search as it was");
    SlideSearch s = c.search();
    bool replayed = false;
    s.onLevel = [&](const std::string& line) {
      replayed = replayed || line.starts_with("first half in the relaxed puzzle: ");
    };
    c.refused(s, what, 17);
    CHECK(replayed);
  }
  {
    INFO("the saved search it was made from gone: the shorter path is given, with a warning");
    c.fresh();
    std::filesystem::remove_all(c.fullFolder);
    const std::optional<Separation> path = c.given(c.search(), what);
    CHECK(path->getMoves() < 17);
    CHECK(std::filesystem::is_empty(c.dir));
  }
}

// And of a relaxed puzzle's half with more moves than its end was deep
// (audit B): an end's depth bounds the relaxed puzzle's moves from that end
// to the meeting from above (C4), so such a half breaks the bound as well.
// Mini heart 20's meeting, paused in its relaxed first half with the path
// on the board kept; its state then says the deeper end four moves less
// deep than it was. Refused with the saved search as it was; with that one
// gone, the relaxed puzzle's halves are held to nothing and the path
// searched on the board is given, with the warning.
TEST_CASE("sliding: a carried-on meeting whose relaxed half has more moves than its end is deep "
          "is refused",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarriedhalf");
  unsigned int says = 0;
  bool goalEnd = false;
  const BrokenBound c(scratch.path(), "first half in the relaxed puzzle: ",
                      [&](sliding::detail::SavedSearch& st) {
                        REQUIRE(st.boardPath.size() == 16);
                        goalEnd = st.side[1].depth > st.side[0].depth;
                        sliding::detail::SavedSide& deeper = st.side[goalEnd ? 1 : 0];
                        // (still no less deep than it was carried on from)
                        REQUIRE(deeper.depth >= deeper.carriedFrom + 4);
                        deeper.depth -= 4;
                        says = deeper.depth;
                      });
  const std::string what = "its two ends met " + std::to_string(says) + " moves from the " +
                           (goalEnd ? "goal" : "start") + ", as its state says, and the " +
                           (goalEnd ? "second" : "first") + " half of the path has ";
  {
    INFO("as the programs run it: refused, the saved search as it was");
    c.refused(c.search(), what, 10);
  }
  {
    INFO("the saved search it was made from gone: the path on the board is given, with a warning");
    c.fresh();
    std::filesystem::remove_all(c.fullFolder);
    const std::optional<Separation> path = c.given(c.search(), what);
    CHECK(path->getMoves() == 15);
    CHECK(std::filesystem::is_empty(c.dir));
  }
}

// The saved search held at a meeting, through the halves of the path (audit
// B): a pause, an abort and a kill there, and a half that stops for the
// disk. The deep cell board from 4 + 4 moves, whose second level made
// meets; every run ends with the path of the search run in one go.
//  - Paused in the first half: the saved search whole, the meeting's state
//    naming it; carried on, it is deleted once the path is joined.
//  - Aborted in the first half: the meeting and the half are thrown away,
//    the saved search is as it was, and the search is made from it again.
//  - Killed at the path's end as the deletion begins, and after it with the
//    meeting's folder still there: the search taken up makes its path again
//    and deletes what is left, told once with the whole saved search's
//    bytes.
//  - Taken up in the halves asked to keep it (SlideSettings::keepSaved): it
//    stays, and nothing is told.
//  - A half that stops for the disk while the saved search is there: the
//    saved search is deleted for it, by the same checks, the meeting's
//    state names none from then on, and the half is carried on as it
//    stopped, not searched again with a window of levels.
TEST_CASE("sliding: a search carried on from a saved search holds it through the halves of its "
          "path",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidefreed_halves");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path aside = scratch.path() / "aside";
  const GridBoard g = deepCellBoard(10);
  const auto mode = [&](const std::filesystem::path& work) {
    SlideSearch s = efficiencySearch(3, work, true);
    s.keepSaved = false;
    return s;
  };
  const std::string fullName = fullSavedAt(g, 3, 8, dir).filename().string();
  FreeCase::copy(dir, aside);
  const std::string carriedName = searchName(g.puz, g.pr(), *g.start, mode(dir)).folder;
  // the search run in one go with the saved search kept: its path
  SlideSearch kept = mode(dir);
  kept.keepSaved = true;
  const std::optional<Separation> keptPath = findSlidePath(g.puz, g.pr(), *g.start, kept);
  REQUIRE(keptPath.has_value());
  REQUIRE(kept.meeting.has_value());
  const auto fresh = [&](const std::filesystem::path& work) { FreeCase::copy(aside, work); };
  // A run of `s` in `work`, watched against the saved search there (`full`);
  // `at`, when not empty: `then` as the search tells the first line that
  // holds it.
  struct Ran {
    SlideSearch search;
    std::optional<Separation> path;
    std::vector<SlideFreed> told;
    std::unique_ptr<FreeWatch> watch;
    bool reached = false;
  };
  const auto run = [&](SlideSearch s, const SavedFull& full, const std::filesystem::path& work,
                       const std::string& at = "",
                       const std::function<void()>& then = nullptr) {
    Ran out;
    out.watch = std::make_unique<FreeWatch>(full, work / carriedName);
    bool reached = false;
    out.watch->watch(s, [&](const std::string& line) {
      if (!at.empty() && !reached && line.find(at) != std::string::npos) {
        reached = true;
        then();
      }
    });
    s.onFreed = [&](const SlideFreed& f) { out.told.push_back(f); };
    out.path = findSlidePath(g.puz, g.pr(), *g.start, s);
    INFO("told with the saved search not as the state asks: " << out.watch->firstWrong());
    CHECK(out.watch->wrong.empty());
    out.reached = reached;
    s.onLog = nullptr;
    s.onFreed = nullptr;
    out.search = std::move(s);
    return out;
  };
  // The run ended with the kept run's path, the saved search deleted and
  // told (once, with `bytes`), and nothing left in `work`.
  const auto toThePath = [&](const Ran& ran, std::uint64_t bytes,
                             const std::filesystem::path& work) {
    REQUIRE(ran.path.has_value());
    CHECK(ran.search.outcome == SlideOutcome::Found);
    CHECK(placesAlong(*ran.path) == placesAlong(*keptPath));
    checkGridPath(g, *ran.path);
    REQUIRE(ran.search.freed.has_value());
    CHECK(ran.search.freed->deleted);
    CHECK(ran.search.freed->bytes == bytes);
    CHECK(ran.search.freed->folder == (work / fullName).string());
    CHECK(ran.told.size() == 1);
    CHECK(std::filesystem::is_empty(work));
  };

  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    const bool abort = kind == StopKind::Abort;
    INFO((abort ? "aborted in the first half" : "paused in the first half"));
    fresh(dir);
    const SavedFull full = savedFullIn(dir / fullName);
    const std::uint64_t bytes = full.freeable();
    const StopSource stop;
    SlideSearch s = mode(dir);
    s.stop = stop.token();
    s.onLevel = [&](const std::string& line) {
      if (line.starts_with("first half: ")) {
        stop.request(kind);
      }
    };
    const Ran first = run(s, full, dir);
    CHECK_FALSE(first.path.has_value());
    CHECK(first.search.outcome == SlideOutcome::Stopped);
    CHECK(first.search.saved == !abort);
    // the saved search as it was, nothing told of it
    CHECK(full.now() == FullNow::Whole);
    CHECK_FALSE(first.search.freed.has_value());
    CHECK(first.told.empty());
    CHECK(first.watch->due + first.watch->deleted + first.watch->done == 0);
    CHECK(first.watch->needed >= 3);
    if (abort) {
      // the meeting and the half thrown away: the saved search alone
      CHECK(foldersIn(dir) == std::set<std::string>{fullName});
    } else {
      REQUIRE(first.search.meeting.has_value());
      CHECK(stateMagic(dir / carriedName) == "BTSLSV09");
      sliding::detail::SavedSearch st;
      REQUIRE(sliding::detail::readState(dir / carriedName, st, true));
      CHECK(st.met);
      CHECK(st.source.toFree);
      CHECK(st.source.bytes == 0);
      CHECK(st.source.searchKey == folderKey(dir / fullName));
    }
    // carried on, or made again from the saved search: to the path, the
    // saved search deleted once it is joined
    const Ran rest = run(mode(dir), full, dir);
    toThePath(rest, bytes, dir);
    CHECK(rest.search.convertedFrom.empty() == !abort);
    CHECK(rest.watch->at(kTwoHalves) >= 0);
    CHECK(rest.watch->at(kTwoHalves) < rest.watch->at(kNoLongerNeeds));
    CHECK(rest.watch->log.says(" no longer needs it, the path through the arrangement its two "
                               "ends met at being whole."));
  }

  // one run to its path, the work folder copied as the deletion begins at
  // the path's end and as it is told: what a run killed there leaves
  const std::filesystem::path begun = scratch.path() / "killed-begun";
  const std::filesystem::path deleted = scratch.path() / "killed-deleted";
  std::uint64_t whole = 0;
  {
    fresh(dir);
    const SavedFull full = savedFullIn(dir / fullName);
    whole = full.freeable();
    SlideSearch s = mode(dir);
    FreeWatch watch(full, dir / carriedName);
    watch.watch(s, [&](const std::string& line) {
      if (line.find(kBegins) != std::string::npos) {
        FreeCase::copy(dir, begun);
      } else if (line.find(kIsDeleted) != std::string::npos) {
        FreeCase::copy(dir, deleted);
      }
    });
    REQUIRE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(watch.wrong.empty());
    REQUIRE(std::filesystem::is_directory(begun));
    REQUIRE(std::filesystem::is_directory(deleted));
  }
  {
    INFO("killed at the path's end as the deletion begins");
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(begun / carriedName, st, true));
    CHECK(st.met);
    CHECK(st.source.toFree);
    CHECK(st.source.bytes == whole);
    const SavedFull full = savedFullIn(begun / fullName);
    REQUIRE(full.now() == FullNow::Whole);
    const Ran ran = run(mode(begun), full, begun);
    toThePath(ran, whole, begun);
    CHECK(ran.search.resumed);
  }
  {
    INFO("killed at the path's end after the deletion, the meeting's folder still there");
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(deleted / carriedName, st, true));
    CHECK(st.met);
    CHECK(st.source.toFree);
    CHECK(st.source.bytes == whole);
    CHECK_FALSE(std::filesystem::exists(deleted / fullName));
    SavedFull gone;
    gone.folder = deleted / fullName;
    gone.folders = {gone.folder};
    gone.was.emplace_back();
    const Ran ran = run(mode(deleted), gone, deleted);
    toThePath(ran, whole, deleted);
    CHECK(ran.watch->log.says("A run before this one deleted it, and ended before the search's "
                              "state said so."));
  }
  {
    INFO("taken up in the halves, asked to keep it");
    fresh(dir);
    const SavedFull full = savedFullIn(dir / fullName);
    const StopSource stop;
    SlideSearch s = mode(dir);
    s.stop = stop.token();
    s.onLevel = [&](const std::string& line) {
      if (line.starts_with("first half: ")) {
        stop.request(StopKind::Pause);
      }
    };
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    SlideSearch rest = mode(dir);
    rest.keepSaved = true;
    SlideLog log;
    log.watch(rest);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
    REQUIRE(path.has_value());
    CHECK(placesAlong(*path) == placesAlong(*keptPath));
    CHECK_FALSE(rest.freed.has_value());
    CHECK(log.says(", which this search was made from, is kept, as asked: this search will not "
                   "delete it."));
    CHECK(full.now() == FullNow::Whole);
    CHECK(foldersIn(dir) == std::set<std::string>{fullName});
  }
  {
    INFO("a half that stops for the disk while the saved search is there");
    fresh(dir);
    const SavedFull full = savedFullIn(dir / fullName);
    const std::uint64_t bytes = full.freeable();
    // (the disk is full for a half's search for as long as the saved search
    // takes it; every level a file, so that the half's search asks for disk)
    int starved = 0;
    int searches = 0;
    SlideSearch s = mode(dir);
    s.memoryLevelBytes = 1;
    s.onHalf = [&](SlideSearch& half, bool) {
      searches++;
      if (std::filesystem::exists(dir / fullName)) {
        starved++;
        half.diskBudget = 1;
      }
    };
    // the meeting's state right after the deletion is told
    std::optional<sliding::detail::SavedSearch> after;
    const Ran ran = run(s, full, dir, "it is carried on with the disk that freed", [&] {
      sliding::detail::SavedSearch st;
      if (sliding::detail::readState(dir / carriedName, st, true)) {
        after = st;
      }
    });
    CHECK(ran.reached);
    toThePath(ran, bytes, dir);
    CHECK(starved == 1);
    CHECK(searches >= 3);
    FreeWatch& watch = *ran.watch;
    CHECK(watch.log.says("The search of the path's first half stopped for the disk, and the saved "
                         "search the whole search was made from is deleted for it: it is carried "
                         "on with the disk that freed."));
    CHECK(watch.log.says(" no longer needs it, its two ends having met and a half of the path "
                         "having stopped for the disk."));
    CHECK_FALSE(watch.log.says("it is searched again with a window of levels"));
    // deleted in the first half, long before the path is joined; the
    // meeting's state names none from then on
    CHECK(watch.at(kIsDeleted) < watch.at("The two halves of the path are joined: "));
    CHECK(watch.done >= 1);
    REQUIRE(after.has_value());
    CHECK(after->met);
    CHECK_FALSE(after->source.toFree);
    REQUIRE(watch.goneAt.has_value());
    CHECK(watch.goneAt->met);
    CHECK(watch.goneAt->source.bytes == bytes);
  }
  std::filesystem::remove_all(dir);
}

// A half that stops for the disk gives up the saved search for good: a path
// that then breaks the search's bound has nothing to be refused for, and is
// given with the warning (audit B). Mini heart 20's meeting made to say 24
// moves, its first half starved of disk while the saved search is there.
TEST_CASE("sliding: a carried-on meeting that gave its saved search up for the disk gives a path "
          "that breaks its bound",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarriedgiven");
  const BrokenBound c(scratch.path(), "first half: ",
                      [](sliding::detail::SavedSearch& st) { st.side[0].depth += 10; });
  const std::uint64_t bytes = savedFullIn(c.fullFolder).freeable();
  SlideSearch s = c.search();
  s.onHalf = [&](SlideSearch& half, bool) {
    if (std::filesystem::exists(c.fullFolder)) {
      half.diskBudget = 1;
    }
  };
  std::vector<SlideFreed> told;
  s.onFreed = [&](const SlideFreed& f) { told.push_back(f); };
  const std::optional<Separation> path = c.given(
      s, "its two ends met after 24 moves, carried on as the relaxed puzzle's from move 7, which "
         "should be no more than the board's fewest, and the path searched on the board through "
         "the arrangement they met at has ");
  CHECK(path->getMoves() < 24);
  REQUIRE(told.size() == 1);
  CHECK(told[0].deleted);
  CHECK(told[0].bytes == bytes);
  CHECK(told[0].folder == c.fullFolder.string());
  CHECK_FALSE(std::filesystem::exists(c.fullFolder));
  CHECK(std::filesystem::is_empty(c.dir));
}

namespace {

// What a search with a window of levels in the relaxed puzzle's keys holds,
// by what it means and not by its files' names: the fields of its state
// that a switch sets, and the keys of each level it names, by end and
// level (the window's and the wall's).
struct CarriedHeld {
  std::array<unsigned int, 2> depth{};
  std::array<unsigned int, 2> carriedFrom{};
  std::array<std::vector<unsigned int>, 2> wall;
  unsigned int window = 0;
  std::uint64_t visited = 0;
  std::uint64_t carriedVisited = 0;
  std::map<std::pair<int, unsigned int>, std::vector<std::uint64_t>> levels;
  bool operator==(const CarriedHeld&) const = default;
};

CarriedHeld carriedHeld(const std::filesystem::path& folder) {
  CarriedHeld out;
  sliding::detail::SavedSearch st;
  REQUIRE(sliding::detail::readState(folder, st, true));
  out.window = st.window;
  out.visited = st.visited;
  out.carriedVisited = st.carriedVisited;
  std::size_t named = 0;
  for (int i = 0; i < 2; i++) {
    const sliding::detail::SavedSide& side = st.side[i];
    const auto at = static_cast<std::size_t>(i);
    out.depth.at(at) = side.depth;
    out.carriedFrom.at(at) = side.carriedFrom;
    const auto keep = [&](unsigned int level, const std::filesystem::path& file) {
      named++;
      out.levels[{i, level}] = relaxedKeysOf(file);
    };
    keep(side.depth, sliding::detail::levelPath(folder, st, i, sliding::detail::SavedLevel::Cur));
    if (side.depth >= 1) {
      keep(side.depth - 1,
           sliding::detail::levelPath(folder, st, i, sliding::detail::SavedLevel::Prev));
    }
    for (std::size_t k = 0; k < side.stored.size(); k++) {
      keep(side.stored[k].first, sliding::detail::storedPath(folder, st, i, k));
    }
    for (const auto& [level, name] : side.wall) {
      out.wall.at(at).push_back(level);
      keep(level, folder / name);
    }
  }
  // nothing but the levels named and the state
  CHECK(filesIn(folder) == named + 1);
  return out;
}

// What the two switches of one search came to (onePassAsSorted).
struct OnePassTally {
  int boards = 0;
  int levels = 0;
  int walled = 0;
  int added = 0;
};

// The board's full search saved `depth` moves deep twice, in the keys it
// has without ranked keys and in ranked keys, each in a work folder of its
// own, and each carried on in Efficiency mode as the relaxed puzzle's: the
// first by the sorted rewrite of its levels (windowFromBoard), the second
// in one pass a level (windowFromRanked). The plan told before either is
// the same but for the room (the levels' bytes alone for one pass); the
// search each switch makes holds the same state and, level for level, the
// same keys, the wall among them; carried on, the two are the same search
// to the same path. Each saved search is as it was all the while (it is
// kept: SlideSettings::keepSaved, as efficiencySearch sets it).
void onePassAsSorted(const Puzzle& puz, const Problem& pr, const Assembly& start, int grid,
                     unsigned int depth, const std::filesystem::path& scratch, OnePassTally& t) {
  struct Made {
    SlideCarryPlan plan;
    CarriedHeld held;
    std::size_t onePassLines = 0;
    std::size_t rewrittenLines = 0;
    std::vector<std::string> levels;
    std::optional<unsigned int> moves;
    std::vector<int> places;
    unsigned int relaxedMoves = 0;
    unsigned int addedMoves = 0;
    std::uint64_t visited = 0;
  };
  std::array<Made, 2> made;
  for (const bool ranked : {false, true}) {
    INFO((ranked ? "saved in ranked keys" : "saved without ranked keys"));
    Made& m = made.at(ranked ? 1 : 0);
    const std::filesystem::path dir = scratch / (ranked ? "ranked" : "packed");
    std::filesystem::remove_all(dir);
    SlideSearch full = nestedSearch(grid);
    full.ranked = ranked;
    full.workDir = dir.string();
    full.maxDepth = depth;
    full.threads = 2;
    CHECK_FALSE(findSlidePath(puz, pr, start, full).has_value());
    REQUIRE(full.outcome == SlideOutcome::Stopped);
    REQUIRE(full.saved);
    REQUIRE(full.rankedKeys == ranked);
    const std::filesystem::path fullFolder = dir / searchName(puz, pr, start, full).folder;
    const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);

    m.plan = slideCarryPlan(puz, pr, start, efficiencySearch(grid, dir, true));
    INFO(m.plan.why);
    REQUIRE(m.plan.carryOn == SlideCarryOn::Relaxed);
    CHECK(m.plan.from == fullFolder.string());
    CHECK(m.plan.roomWhy.empty());

    // the switch alone: stopped by the depth before any level is made
    SlideSearch s = efficiencySearch(grid, dir, true);
    s.maxDepth = depth;
    SlideLog log;
    log.watch(s);
    CHECK_FALSE(findSlidePath(puz, pr, start, s).has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    CHECK(s.convertedFrom == fullFolder.string());
    CHECK(s.relaxedSearch);
    {
      const std::lock_guard<std::mutex> lock(log.m);
      for (const std::string& line : log.lines) {
        if (line.find(" is written again in the relaxed puzzle's keys in one pass: ") !=
            std::string::npos) {
          m.onePassLines++;
        } else if (line.find(" is written again in the relaxed puzzle's keys: ") !=
                   std::string::npos) {
          m.rewrittenLines++;
        }
      }
    }
    REQUIRE(std::filesystem::is_directory(m.plan.into));
    CHECK(stateMagic(m.plan.into) == "BTSLSV08");
    m.held = carriedHeld(m.plan.into);
    CHECK(snapshot(fullFolder) == was);

    // carried on to its path
    SlideSearch rest = efficiencySearch(grid, dir, true);
    LevelSizes levels;
    levels.watch(rest);
    const std::optional<Separation> path = findSlidePath(puz, pr, start, rest);
    CHECK(rest.outcome != SlideOutcome::Disk);
    CHECK(rest.error.empty());
    m.levels = levels.lines;
    m.visited = rest.visited;
    m.relaxedMoves = rest.relaxedMoves;
    m.addedMoves = rest.addedMoves;
    if (path) {
      m.moves = path->getMoves();
      m.places = placesAlong(*path);
    }
    CHECK(snapshot(fullFolder) == was);
    CHECK(foldersIn(dir) == std::set<std::string>{fullFolder.filename().string()});
    std::filesystem::remove_all(dir);
  }
  const Made& sorted = made[0];
  const Made& once = made[1];
  // the plan: the same levels in the same order; the room of the sorted
  // rewrite its runs too, of the one pass the levels' bytes alone
  REQUIRE(once.plan.levels.size() == sorted.plan.levels.size());
  std::uint64_t largest = 0;
  for (std::size_t i = 0; i < once.plan.levels.size(); i++) {
    CHECK(once.plan.levels[i].side == sorted.plan.levels[i].side);
    CHECK(once.plan.levels[i].level == sorted.plan.levels[i].level);
    CHECK(once.plan.levels[i].wall == sorted.plan.levels[i].wall);
    largest = std::max(largest, sorted.plan.levels[i].bytes);
  }
  CHECK(once.plan.depth == sorted.plan.depth);
  CHECK(sorted.plan.room == sorted.plan.bytes + 2 * largest);
  CHECK(once.plan.room == once.plan.bytes);
  CHECK(std::filesystem::path(once.plan.into).filename() ==
        std::filesystem::path(sorted.plan.into).filename());
  // each level written the one way or the other, every one
  CHECK(sorted.onePassLines == 0);
  CHECK(sorted.rewrittenLines == sorted.plan.levels.size());
  CHECK(once.rewrittenLines == 0);
  CHECK(once.onePassLines == once.plan.levels.size());
  // what the switch made, and the search from there on
  CHECK(once.held == sorted.held);
  CHECK(once.levels == sorted.levels);
  CHECK(once.visited == sorted.visited);
  CHECK(once.moves == sorted.moves);
  CHECK(once.places == sorted.places);
  CHECK(once.relaxedMoves == sorted.relaxedMoves);
  CHECK(once.addedMoves == sorted.addedMoves);
  t.boards++;
  t.levels += static_cast<int>(once.plan.levels.size());
  t.walled += std::ranges::any_of(once.plan.levels, &SlideCarryLevel::wall) ? 1 : 0;
  t.added += once.addedMoves != 0 ? 1 : 0;
}

}  // namespace

// The switch of a saved search in ranked keys (docs/SLIDE-RELAXED-SWITCH-
// PLAN.md, stage 11; what a solve without Efficiency mode saves where the
// board has a cell model): each level it takes is read once in order, each
// rank divided by the values of the stops in the empty cells and equal
// neighbors dropped (CellModel::relaxedOf), with no runs, no sort and no
// merge; the room asked is the levels' bytes. It makes the search the
// sorted rewrite makes of the same search saved in other keys: the same
// state, the same levels and wall key for key, the same search from there
// to the same path. Boards with one and two empty cells, copies, a block of
// two cells, levels of hundreds, the fixture; cuts with a wall and ends
// too shallow for one.
TEST_CASE("sliding: a saved search in ranked keys is carried on as the relaxed puzzle's in one "
          "pass",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slidecarried_onepass");
  OnePassTally t;
  const auto of = [&](const GridBoard& g, int grid, unsigned int depth) {
    onePassAsSorted(g.puz, g.pr(), *g.start, grid, depth, scratch.path(), t);
  };
  {
    INFO("the deep cell board (one empty cell)");
    of(deepCellBoard(10), 3, 7);
    of(deepCellBoard(10), 3, 2);
  }
  {
    INFO("walked cell board 4 (one empty cell)");
    of(walkedCellBoard(4, 8), 3, 9);
  }
  {
    INFO("walked cell board 125 (two empty cells)");
    of(walkedCellBoard(125, 8), 3, 4);
  }
  {
    INFO("mini heart 20 (the relaxed puzzle a move short)");
    of(miniHeartBoard(20, 4), 6, 7);
  }
  {
    INFO("mini heart 3 with copies");
    of(miniHeartBoard(3, 4, true), 6, 5);
  }
  {
    INFO("wide heart with copies");
    of(wideHeartBoard(true, 3), 6, 12);
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    onePassAsSorted(heart, heart.getProblem(0), start, 6, 2, scratch.path(), t);
  }
  WARN("switched in one pass as by the sorted rewrite: " << t.boards << " searches, " << t.levels
                                                        << " levels, " << t.walled
                                                        << " with a wall, " << t.added
                                                        << " with moves added to the path");
  CHECK(t.boards == 8);
  CHECK(t.levels >= 40);
  CHECK(t.walled >= 5);
  CHECK(t.added >= 1);

  // A level file that is no level of the board's ranks, and a stop: refused
  // with nothing left, the saved search as it was.
  const GridBoard g = deepCellBoard(10);
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path out = scratch.path() / "out";
  std::filesystem::create_directories(out);
  SlideSearch full = nestedSearch(3);
  full.ranked = true;
  full.workDir = work.string();
  full.maxDepth = 7;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
  REQUIRE(full.saved);
  const std::filesystem::path folder = work / searchName(g.puz, g.pr(), *g.start, full).folder;
  const std::filesystem::path level = savedLevelFiles(folder)[0].back();
  const std::map<std::string, FileSnapshot> was = snapshot(folder);
  const std::uint64_t budget = std::uint64_t{64} << 20;
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    INFO((kind == StopKind::Pause ? "a pause" : "an abort"));
    const StopSource stop;
    stop.request(kind);
    SlideSearch s = nestedSearch(3);
    s.stop = stop.token();
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, s,
                                           {{level, out / "relaxed.keys"}}, true, budget, true);
    REQUIRE_FALSE(made.has_value());
    CHECK(made.error().code == Errc::InvalidState);
    CHECK(std::filesystem::is_empty(out));
    CHECK(snapshot(folder) == was);
  }
  {
    // a key past every rank of the board
    levels::KeySet<std::uint64_t> bad;
    REQUIRE(bad.create(out / "bad.keys"));
    REQUIRE(bad.add(relaxedKeysOf(level).front()));
    REQUIRE(bad.add(~std::uint64_t{0} - 1));
    REQUIRE(bad.finish());
    bad.keepFile();
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, nestedSearch(3),
                                           {{out / "bad.keys", out / "made.keys"}}, true, budget,
                                           true);
    REQUIRE_FALSE(made.has_value());
    CHECK(made.error().code == Errc::InvalidArgument);
    CHECK(made.error().message == "it holds a key that is no rank of the board");
    CHECK_FALSE(std::filesystem::exists(out / "made.keys"));
  }
  {
    // (audit D) the saved level damaged: two of its keys the other way
    // round, or a key below the board's count that is the rank of no
    // arrangement (0: every small piece in the first cell) before its
    // keys: refused as the sorted rewrite refuses them, nothing made, the
    // saved search as it was
    const std::vector<std::uint64_t> keys = relaxedKeysOf(level);
    REQUIRE(keys.size() >= 3);
    REQUIRE(keys.front() != 0);
    std::vector<std::uint64_t> swapped = keys;
    std::swap(swapped[1], swapped[2]);
    std::vector<std::uint64_t> noRank = keys;
    noRank.insert(noRank.begin(), 0);
    for (const auto& [file, written, code, message] :
         {std::tuple{"swapped.keys", swapped, Errc::IoError,
                     "it could not be read, or is not a whole level file"},
          std::tuple{"norank.keys", noRank, Errc::InvalidArgument,
                     "it holds an arrangement the ranked keys cannot tell"}}) {
      INFO(file);
      levels::KeySet<std::uint64_t> bad;
      REQUIRE(bad.create(out / file));
      for (const std::uint64_t k : written) {
        REQUIRE(bad.add(k));
      }
      REQUIRE(bad.finish());
      bad.keepFile();
      const Result<std::vector<sliding::detail::RecodedLevel>> made =
          sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, nestedSearch(3),
                                             {{out / file, out / "made.keys"}}, true, budget,
                                             true);
      REQUIRE_FALSE(made.has_value());
      CHECK(made.error().code == code);
      CHECK(made.error().message == message);
      CHECK_FALSE(std::filesystem::exists(out / "made.keys"));
      CHECK(snapshot(folder) == was);
    }
    // (the level as it is goes through)
    const Result<std::vector<sliding::detail::RecodedLevel>> made =
        sliding::detail::recodeSavedLevels(g.puz, g.pr(), *g.start, nestedSearch(3),
                                           {{level, out / "made.keys"}}, true, budget, true);
    REQUIRE(made.has_value());
    std::filesystem::remove(out / "made.keys");
    CHECK(snapshot(folder) == was);
  }
  // the switch itself stopped before its first level is written, and as its
  // disk fails: nothing of the search made is left, the saved search is as
  // it was, and the switch made again goes through
  for (const StopKind kind : {StopKind::Pause, StopKind::Abort}) {
    INFO((kind == StopKind::Pause ? "a pause" : "an abort"));
    const StopSource stop;
    stop.request(kind);
    SlideSearch s = efficiencySearch(3, work, true);
    s.stop = stop.token();
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Stopped);
    CHECK(foldersIn(work) == std::set<std::string>{folder.filename().string()});
    CHECK(snapshot(folder) == was);
  }
  // (marks within what the switch writes: fewer bytes than the levels take
  // as they are)
  const std::uint64_t taken =
      slideCarryPlan(g.puz, g.pr(), *g.start, efficiencySearch(3, work, true)).bytes;
  REQUIRE(taken >= 64);
  for (const std::uint64_t failAt : {std::uint64_t{1}, taken / 8, taken / 3}) {
    INFO("the disk fails after " << failAt << " bytes");
    SlideSearch s = efficiencySearch(3, work, true);
    s.maxDepth = 7;
    s.failWriteAt = failAt;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    CHECK(s.outcome == SlideOutcome::Disk);
    CHECK(s.fromSavedRefused);
    CHECK(foldersIn(work) == std::set<std::string>{folder.filename().string()});
    CHECK(snapshot(folder) == was);
  }
  SlideSearch again = efficiencySearch(3, work, true);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, again);
  REQUIRE(path.has_value());
  CHECK(again.convertedFrom == folder.string());
  checkGridPath(g, *path);
  CHECK(snapshot(folder) == was);
  std::filesystem::remove_all(work);
}

namespace {

// The search a solve's options make of a start (slideSearchFor, as the
// session and the command line make it), on one thread so that its files
// are the same from run to run.
SlideSearch solveSearch(const SlidingOptions& options, const std::filesystem::path& dir) {
  SlideSearch s = slideSearchFor(options, options.grid);
  s.workDir = dir.string();
  s.threads = 1;
  return s;
}

}  // namespace

// Ranked keys by default (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11;
// SlideSettings::rankedDefault, which slideSettingsFor sets for a solve
// with nested slides on a grid without Efficiency mode): a new search from
// both ends on a board with a cell model runs in ranked keys under the
// ranked search's name, level for level the search in the keys of before
// (SlidingOptions::packedKeys), to the same path; either of the two names
// is found and carried on, in the keys it was saved in.
TEST_CASE("sliding: a solve's searches from both ends of a cell board are in ranked keys by default",
          "[sliding][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slideranked_default");
  const std::filesystem::path dir = scratch.path() / "work";
  const auto options = [](int grid, bool packed) {
    SlidingOptions o;
    o.nested = true;
    o.grid = grid;
    o.packedKeys = packed;
    return o;
  };
  // the settings: where Efficiency mode would apply but for its box
  {
    const SlideSettings byDefault = slideSettingsFor(options(3, false), 3);
    CHECK(byDefault.rankedDefault);
    CHECK_FALSE(byDefault.ranked);
    CHECK_FALSE(byDefault.relaxed);
    CHECK(byDefault.window == 0);
    CHECK_FALSE(slideSettingsFor(options(3, true), 3).rankedDefault);
    // (the grid a solve found for the board counts as one asked for)
    CHECK(slideSettingsFor(options(0, false), 3).rankedDefault);
    CHECK_FALSE(slideSettingsFor(options(0, false), 0).rankedDefault);
    SlidingOptions flat = options(3, false);
    flat.nested = false;
    CHECK_FALSE(slideSettingsFor(flat, 3).rankedDefault);
    SlidingOptions mode = options(3, false);
    mode.efficiency = true;
    CHECK_FALSE(slideSettingsFor(mode, 3).rankedDefault);
    CHECK(slideSettingsFor(mode, 3).ranked);
    // no part of what Continue's refusal compares
    CHECK(namesDiffer(slideNaming(options(3, false), 3), slideNaming(options(3, true), 3)).empty());
  }
  int boards = 0;
  const auto both = [&](const Puzzle& puz, const Problem& pr, const Assembly& start, int grid,
                        unsigned int depth) {
    std::filesystem::remove_all(dir);
    const SlideSearch byDefault = solveSearch(options(grid, false), dir);
    const SlideSearch packed = solveSearch(options(grid, true), dir);
    // the names: the ranked search's, and the one a search always had
    SlideSearch asked = nestedSearch(grid);
    asked.ranked = true;
    const SlideSearchName rankedName = searchName(puz, pr, start, byDefault);
    const SlideSearchName packedName = searchName(puz, pr, start, packed);
    REQUIRE(rankedName.rankedKeys);
    CHECK(rankedName.keyWidth == 64);
    CHECK_FALSE(rankedName.relaxed);
    CHECK_FALSE(packedName.rankedKeys);
    CHECK(rankedName.folder == searchName(puz, pr, start, asked).folder);
    CHECK(packedName.folder == searchName(puz, pr, start, nestedSearch(grid)).folder);
    REQUIRE(rankedName.folder != packedName.folder);

    // in memory: the same levels, the same path
    SlideSearch a = byDefault;
    a.workDir.clear();
    LevelSizes rankedLevels;
    rankedLevels.watch(a);
    const std::optional<Separation> rankedPath = findSlidePath(puz, pr, start, a);
    SlideSearch b = packed;
    b.workDir.clear();
    LevelSizes packedLevels;
    packedLevels.watch(b);
    const std::optional<Separation> packedPath = findSlidePath(puz, pr, start, b);
    CHECK(a.rankedKeys);
    CHECK(a.unrankedWhy.empty());
    CHECK_FALSE(b.rankedKeys);
    CHECK(b.unrankedWhy.empty());
    CHECK(rankedLevels.fromGoal());
    CHECK(rankedLevels.lines == packedLevels.lines);
    CHECK(a.visited == b.visited);
    CHECK(a.outcome == b.outcome);
    REQUIRE(rankedPath.has_value() == packedPath.has_value());
    if (rankedPath) {
      CHECK(rankedPath->getMoves() == packedPath->getMoves());
    }

    // saved in the keys of before: found before anything is begun, and
    // carried on in them
    SlideSearch first = packed;
    first.maxDepth = depth;
    // (audit D) with nothing saved in ranked keys, nothing said of one
    std::vector<std::string> firstSaid;
    first.onLog = [&](LogLevel level, const std::string& line) {
      if (level == LogLevel::Info) {
        firstSaid.push_back(line);
      }
    };
    CHECK_FALSE(findSlidePath(puz, pr, start, first).has_value());
    REQUIRE(first.saved);
    REQUIRE(foldersIn(dir) == std::set<std::string>{packedName.folder});
    CHECK_FALSE(std::ranges::any_of(firstSaid, [](const std::string& line) {
      return line.find("saved in ranked keys") != std::string::npos;
    }));
    SlideSearch rest = byDefault;
    LevelSizes restLevels;
    restLevels.watch(rest);
    const std::optional<Separation> restPath = findSlidePath(puz, pr, start, rest);
    CHECK(rest.resumed);
    CHECK_FALSE(rest.rankedKeys);
    // (audit D) why not, truly: the board has a cell model
    CHECK(rest.unrankedWhy == "the search was saved in the keys of before, and is carried on in "
                              "them");
    REQUIRE(restPath.has_value() == packedPath.has_value());
    if (restPath) {
      CHECK(restPath->getMoves() == packedPath->getMoves());
    }
    CHECK(rest.visited == b.visited);
    CHECK(std::filesystem::is_empty(dir));

    // saved by default: under the ranked search's name, carried on by the
    // default and by a search asked for ranked keys alike; the keys of
    // before asked for begin beside it
    for (const bool byAsked : {false, true}) {
      INFO((byAsked ? "carried on with ranked keys asked for" : "carried on by default"));
      SlideSearch saved = byDefault;
      saved.maxDepth = depth;
      CHECK_FALSE(findSlidePath(puz, pr, start, saved).has_value());
      REQUIRE(saved.saved);
      CHECK(saved.rankedKeys);
      REQUIRE(foldersIn(dir) == std::set<std::string>{rankedName.folder});
      const std::map<std::string, FileSnapshot> was = snapshot(dir / rankedName.folder);
      SlideSearch beside = packed;
      beside.maxDepth = 1;
      // (audit D) and says so, with how to carry the saved one on
      std::vector<std::string> besideSaid;
      beside.onLog = [&](LogLevel level, const std::string& line) {
        if (level == LogLevel::Info) {
          besideSaid.push_back(line);
        }
      };
      CHECK_FALSE(findSlidePath(puz, pr, start, beside).has_value());
      CHECK_FALSE(beside.resumed);
      CHECK(std::ranges::count(besideSaid,
                               "This start has a search saved in ranked keys (" +
                                   rankedName.folder +
                                   "), which a search with --slide-packed-keys leaves as it is "
                                   "and does not carry on: this one is in the keys of before, "
                                   "beside it. Carry the saved one on without "
                                   "--slide-packed-keys.") == 1);
      CHECK(snapshot(dir / rankedName.folder) == was);
      // (both saved now: the ranked one is the one carried on)
      SlideSearch on = byDefault;
      if (byAsked) {
        on = asked;
        on.workDir = dir.string();
        on.threads = 1;
      }
      const std::optional<Separation> onPath = findSlidePath(puz, pr, start, on);
      CHECK(on.resumed);
      CHECK(on.rankedKeys);
      CHECK(on.visited == a.visited);
      REQUIRE(onPath.has_value() == rankedPath.has_value());
      if (onPath) {
        CHECK(onPath->getMoves() == rankedPath->getMoves());
      }
      CHECK_FALSE(std::filesystem::exists(dir / rankedName.folder));
      std::filesystem::remove_all(dir);
    }
    boards++;
  };
  {
    INFO("the deep cell board");
    const GridBoard g = deepCellBoard(10);
    both(g.puz, g.pr(), *g.start, 3, 5);
  }
  {
    INFO("mini heart 20");
    const GridBoard g = miniHeartBoard(20, 4);
    both(g.puz, g.pr(), *g.start, 6, 7);
  }
  {
    INFO("walked cell board 125");
    const GridBoard g = walkedCellBoard(125, 8);
    both(g.puz, g.pr(), *g.start, 3, 3);
  }
  {
    INFO("cell board 14 (no path)");
    const GridBoard g = cellBoard(14, true);
    both(g.puz, g.pr(), *g.start, 3, 12);
  }
  {
    INFO("wide heart with copies");
    const GridBoard g = wideHeartBoard(true, 3);
    both(g.puz, g.pr(), *g.start, 6, 12);
  }
  {
    INFO("the fixture slide_relaxed_heart");
    Puzzle heart = test::loadFixture("sliding/slide_relaxed_heart.xmpuzzle");
    const Assembly start = fixtureStart(heart, 0);
    both(heart, heart.getProblem(0), start, 6, 2);
  }
  {
    INFO("the fixture slide_carried_cells");
    Puzzle cells = test::loadFixture("sliding/slide_carried_cells.xmpuzzle");
    const Assembly start = fixtureStart(cells, 0);
    both(cells, cells.getProblem(0), start, 3, 5);
  }
  CHECK(boards == 7);

  // With a window of levels and windowFromSaved, not Efficiency mode (the
  // command line's switches): the window of a search saved in the keys of
  // before is linked in those keys, as it was, never written again (only
  // ranked keys asked for by name do that); of one saved in ranked keys,
  // linked in ranked keys.
  {
    const GridBoard g = deepCellBoard(10);
    for (const bool packedSaved : {true, false}) {
      INFO((packedSaved ? "saved in the keys of before" : "saved in ranked keys"));
      std::filesystem::remove_all(dir);
      SlideSearch first = solveSearch(options(3, packedSaved), dir);
      first.maxDepth = 6;
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.saved);
      const std::string fullName = searchName(g.puz, g.pr(), *g.start, first).folder;
      SlidingOptions windowed = options(3, false);
      windowed.window = 3;
      windowed.windowFromSaved = true;
      SlideSearch w = solveSearch(windowed, dir);
      w.keepSaved = true;
      const SlideCarryPlan plan = slideCarryPlan(g.puz, g.pr(), *g.start, w);
      CHECK(plan.carryOn == SlideCarryOn::Linked);
      CHECK(plan.from == (dir / fullName).string());
      SlideLog log;
      log.watch(w);
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, w);
      REQUIRE(path.has_value());
      CHECK(w.convertedFrom == (dir / fullName).string());
      CHECK(w.rankedKeys == !packedSaved);
      CHECK(log.says("linked to its files"));
      CHECK_FALSE(log.says("written again"));
      checkGridPath(g, *path);
    }
  }
  // Efficiency mode on a board that has ranked keys and no relaxed puzzle,
  // its search saved in ranked keys by default: the mode's window is linked
  // to it (the same keys), where one saved in the keys of before is written
  // again in ranked keys.
  {
    bool boardMade = false;
    const GridBoard g = pocketBoard(1132, boardMade);
    REQUIRE(boardMade);
    for (const bool packedSaved : {true, false}) {
      INFO((packedSaved ? "saved in the keys of before" : "saved in ranked keys"));
      std::filesystem::remove_all(dir);
      SlideSearch first = solveSearch(options(3, packedSaved), dir);
      first.maxDepth = 4;
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.saved);
      CHECK(first.rankedKeys == !packedSaved);
      const std::string fullName = searchName(g.puz, g.pr(), *g.start, first).folder;
      SlideSearch mode = efficiencySearch(3, dir, true);
      const SlideCarryPlan plan = slideCarryPlan(g.puz, g.pr(), *g.start, mode);
      INFO(plan.why);
      CHECK(plan.carryOn == (packedSaved ? SlideCarryOn::Ranked : SlideCarryOn::Linked));
      CHECK(plan.from == (dir / fullName).string());
      SlideLog log;
      log.watch(mode);
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, mode);
      REQUIRE(path.has_value());
      CHECK(mode.convertedFrom == (dir / fullName).string());
      CHECK(mode.rankedKeys);
      CHECK_FALSE(mode.relaxedSearch);
      CHECK(log.says(packedSaved ? "written again in ranked keys" : "linked to its files"));
      checkGridPath(g, *path);
    }
  }
  std::filesystem::remove_all(dir);
}

// What the default does not reach is named, saved and searched as before,
// to the byte (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11): a board with
// no cell model, a search held to the start alone, a search whose goal is
// more than one arrangement (from the start alone, the stops of a cell as
// one), a search with the stops apart that cannot go from the goal, and
// searches without nested slides or without a grid. Each is run with the
// default's settings and with the keys of before asked for
// (SlidingOptions::packedKeys), on one thread, stopped at a depth: one
// name, and folders alike in every byte, state.bin and level files.
TEST_CASE("sliding: a search the ranked default does not reach is named and saved as before",
          "[sliding][cells][window][carry][resume]") {
  const ScratchDir scratch("slideranked_unreached");
  int searches = 0;
  int looseOnes = 0;
  int fromBoth = 0;
  const auto same = [&](const Puzzle& puz, const Problem& pr, const Assembly& start,
                        SlidingOptions o, unsigned int depth) {
    std::array<std::map<std::string, std::string>, 2> files;
    std::array<SlideSearchName, 2> names;
    std::array<std::vector<std::string>, 2> levels;
    std::array<std::uint64_t, 2> visited{};
    bool loose = false;
    bool goalEnd = false;
    for (const bool packed : {false, true}) {
      const auto k = static_cast<std::size_t>(packed ? 1 : 0);
      const std::filesystem::path dir = scratch.path() / (packed ? "packed" : "default");
      std::filesystem::remove_all(dir);
      o.packedKeys = packed;
      SlideSearch s = solveSearch(o, dir);
      names.at(k) = searchName(puz, pr, start, s);
      s.maxDepth = depth;
      LevelSizes sizes;
      sizes.watch(s);
      SlideLog log;
      log.watch(s);
      (void)findSlidePath(puz, pr, start, s);
      REQUIRE(s.outcome == SlideOutcome::Stopped);
      REQUIRE(s.saved);
      CHECK_FALSE(s.rankedKeys);
      // (said to who reads the debug lines, where the default applied)
      CHECK(log.says("The keys are not ranked, as they are where a board of grid cells is "
                     "searched from both ends: ") == (!packed && s.rankedDefault));
      CHECK_FALSE(log.says("The keys are not ranked: "));
      files.at(k) = folderFiles(dir);
      levels.at(k) = sizes.lines;
      visited.at(k) = s.visited;
      loose = s.looseStops;
      goalEnd = sizes.fromGoal();
      std::filesystem::remove_all(dir);
    }
    CHECK_FALSE(names[0].rankedKeys);
    CHECK(names[0].folder == names[1].folder);
    CHECK(names[0].keyWidth == names[1].keyWidth);
    CHECK(names[0].looseStops == names[1].looseStops);
    CHECK(levels[0] == levels[1]);
    CHECK(visited[0] == visited[1]);
    REQUIRE(files[0].size() >= 2);
    CHECK(files[0].contains(names[0].folder + "/state.bin"));
    CHECK(files[0] == files[1]);
    searches++;
    looseOnes += loose ? 1 : 0;
    fromBoth += goalEnd ? 1 : 0;
  };
  const auto nested = [](int grid) {
    SlidingOptions o;
    o.nested = true;
    o.grid = grid;
    return o;
  };
  {
    // (decision 0033's boards: two small pieces fit one cell together)
    INFO("a board with no cell model, from both ends");
    const GridBoard g = settledHeartBoard(kHeartSeeds[0]);
    same(g.puz, g.pr(), *g.start, nested(3), 4);
  }
  {
    INFO("a cell board held to the start alone");
    const GridBoard g = deepCellBoard(10);
    SlidingOptions o = nested(3);
    o.oneEnd = true;
    same(g.puz, g.pr(), *g.start, o, 4);
  }
  {
    // the first such board with a path of four moves or more, either way
    INFO("a cell board whose goal is more than one arrangement");
    bool found = false;
    for (std::uint64_t seed = 1; seed <= 60 && !found; seed++) {
      const GridBoard g = cellBoard(seed, false);
      SlidingOptions apart = nested(3);
      apart.gridStopsApart = true;
      std::array<unsigned int, 2> moves{};
      bool startAlone = true;
      for (const bool stopsApart : {false, true}) {
        SlideSearch memory = solveSearch(stopsApart ? apart : nested(3), {});
        LevelSizes sizes;
        sizes.watch(memory);
        const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, memory);
        moves.at(stopsApart ? 1 : 0) = path ? path->getMoves() : 0;
        startAlone = startAlone && !sizes.fromGoal() && !memory.rankedKeys;
      }
      if (!startAlone || moves[0] < 4 || moves[1] < 4) {
        continue;
      }
      found = true;
      INFO("cell board " << seed);
      same(g.puz, g.pr(), *g.start, nested(3), moves[0] - 2);
      // the same with the stops of a cell told apart
      same(g.puz, g.pr(), *g.start, apart, moves[1] - 2);
    }
    CHECK(found);
  }
  {
    INFO("a cell board without nested slides");
    const GridBoard g = deepCellBoard(10);
    SlidingOptions o = nested(3);
    o.nested = false;
    same(g.puz, g.pr(), *g.start, o, 3);
  }
  {
    INFO("a cell board without a grid");
    const GridBoard g = deepCellBoard(10);
    same(g.puz, g.pr(), *g.start, nested(0), 3);
  }
  CHECK(searches == 6);
  CHECK(looseOnes >= 1);
  CHECK(fromBoth >= 1);
}

// The relaxed puzzle (SlideSettings::relaxed) names a search of its own:
// stopped and carried on, it goes on where it stopped, to the relaxed
// puzzle's moves; a search that tells every stop apart never takes it up,
// nor the reverse (their levels are not the same arrangements).
TEST_CASE("sliding: a relaxed search is saved and carried on by itself alone",
          "[sliding][cells][relaxed][resume][parallel]") {
  const ScratchDir scratch("sliderelaxed");
  const std::filesystem::path dir = scratch.path() / "work";
  // a small "1 to 8 Heart" whose relaxed puzzle takes a move less (14, 15;
  // its path replayed on the board takes 15)
  const GridBoard g = miniHeartBoard(20, 4);
  for (const unsigned int window : {0U, 3U}) {
    INFO("window " << window);
    const auto search = [&](bool relaxed) {
      SlideSearch s = nestedSearch(6);
      s.window = window;
      // (ranked either way: the keys alone do not tell the two apart)
      s.ranked = true;
      s.relaxed = relaxed;
      s.threads = 2;
      s.workDir = dir.string();
      return s;
    };
    SlideSearch straight = search(true);
    straight.workDir.clear();
    LevelSizes all;
    all.watch(straight);
    const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
    REQUIRE(whole.has_value());
    REQUIRE(straight.relaxedSearch);
    const unsigned int moves = whole->getMoves();
    SlideSearch apart = search(false);
    apart.workDir.clear();
    const std::optional<Separation> real = findSlidePath(g.puz, g.pr(), *g.start, apart);
    REQUIRE(real.has_value());
    CHECK_FALSE(apart.relaxedSearch);
    CHECK(apart.rankedKeys);
    const unsigned int realMoves = real->getMoves();
    // (the relaxed path a move short, replayed with the move added)
    CHECK(straight.relaxedMoves < realMoves);
    CHECK(straight.addedMoves >= realMoves - straight.relaxedMoves);
    CHECK(moves == straight.relaxedMoves + straight.addedMoves);
    CHECK(straight.visited < apart.visited);
    const SlideSearchName relaxedName = searchName(g.puz, g.pr(), *g.start, search(true));
    const SlideSearchName apartName = searchName(g.puz, g.pr(), *g.start, search(false));
    CHECK(relaxedName.relaxed);
    CHECK(relaxedName.rankedKeys);
    CHECK(relaxedName.keyWidth == 64);
    CHECK_FALSE(relaxedName.looseStops);
    CHECK_FALSE(apartName.relaxed);
    REQUIRE(relaxedName.folder != apartName.folder);
    const std::filesystem::path relaxedFolder = dir / relaxedName.folder;
    const std::filesystem::path apartFolder = dir / apartName.folder;

    for (const unsigned int depth : {1U, 3U, straight.relaxedMoves - 1U}) {
      INFO("stopped " << depth << " moves deep");
      LevelSizes levels;
      SlideSearch first = search(true);
      first.maxDepth = depth;
      levels.watch(first);
      CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
      REQUIRE(first.outcome == SlideOutcome::Stopped);
      REQUIRE(first.saved);
      CHECK(first.relaxedSearch);
      CHECK(stateMagic(relaxedFolder) == (window == 0 ? "BTSLSV02" : "BTSLSV03"));
      const std::map<std::string, FileSnapshot> was = snapshot(relaxedFolder);
      // a search with every stop told apart begins afresh beside it
      SlideSearch other = search(false);
      const std::optional<Separation> otherPath = findSlidePath(g.puz, g.pr(), *g.start, other);
      REQUIRE(otherPath.has_value());
      CHECK_FALSE(other.resumed);
      CHECK_FALSE(other.relaxedSearch);
      CHECK(otherPath->getMoves() == realMoves);
      CHECK(snapshot(relaxedFolder) == was);
      // and the same search carries it on, to the path of one run: asked
      // for without ranked keys it is the same search (the relaxed puzzle's
      // keys are its ranks either way: checkpoint B, finding 5)
      SlideSearch rest = search(true);
      rest.ranked = false;
      levels.watch(rest);
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
      REQUIRE(path.has_value());
      CHECK(rest.resumed);
      CHECK(rest.relaxedSearch);
      CHECK(path->getMoves() == moves);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(rest.visited == straight.visited);
      CHECK(levels.lines == all.lines);
      CHECK(std::filesystem::is_empty(dir));
    }

    // the reverse: a search with every stop told apart stopped, the relaxed
    // one begins afresh, and the first carries its own on
    SlideSearch first = search(false);
    first.maxDepth = 3;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    CHECK_FALSE(first.relaxedSearch);
    const std::map<std::string, FileSnapshot> was = snapshot(apartFolder);
    SlideSearch relaxed = search(true);
    const std::optional<Separation> relaxedPath = findSlidePath(g.puz, g.pr(), *g.start, relaxed);
    REQUIRE(relaxedPath.has_value());
    CHECK_FALSE(relaxed.resumed);
    CHECK(relaxedPath->getMoves() == moves);
    CHECK(snapshot(apartFolder) == was);

    // a relaxed search with a window of levels asked to begin from a saved
    // search that keeps every level: from this one, which tells every stop
    // apart in ranked keys, as from the board's own search saved without
    // them (the cases above), its levels written in one pass
    // (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11; the cases of the switch
    // in one pass, below); the saved search left as it is
    if (window == 0) {
      SlideSearch from = search(true);
      from.window = 3;
      from.windowFromSaved = true;
      // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
      from.keepSaved = true;
      const std::optional<Separation> carried = findSlidePath(g.puz, g.pr(), *g.start, from);
      REQUIRE(carried.has_value());
      CHECK_FALSE(from.fromSavedRefused);
      CHECK(from.convertedFrom == apartFolder.string());
      CHECK(from.relaxedSearch);
      CHECK(from.carriedFrom[0] + from.carriedFrom[1] == 3);
      CHECK(carried->getMoves() >= realMoves);
      checkGridPath(g, *carried);
      CHECK(snapshot(apartFolder) == was);
    }
    SlideSearch plain = search(false);
    const std::optional<Separation> plainPath = findSlidePath(g.puz, g.pr(), *g.start, plain);
    REQUIRE(plainPath.has_value());
    CHECK(plain.resumed);
    CHECK(plainPath->getMoves() == realMoves);
    CHECK(std::filesystem::is_empty(dir));
  }

  // from a saved relaxed search that keeps every level: its newest levels
  // linked, and carried on to the relaxed puzzle's moves. The saved search
  // was asked for the relaxed puzzle alone and the window's for ranked keys
  // as well (as Efficiency mode asks): the same relaxed search, found.
  const auto keeping = [&] {
    SlideSearch s = nestedSearch(6);
    s.relaxed = true;
    s.threads = 2;
    s.workDir = dir.string();
    return s;
  };
  const auto windowed = [&] {
    SlideSearch s = keeping();
    s.ranked = true;
    s.window = 3;
    s.windowFromSaved = true;
    // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
    s.keepSaved = true;
    return s;
  };
  SlideSearch fresh = windowed();
  fresh.windowFromSaved = false;
  fresh.workDir.clear();
  LevelSizes freshLevels;
  freshLevels.watch(fresh);
  const std::optional<Separation> freshPath = findSlidePath(g.puz, g.pr(), *g.start, fresh);
  REQUIRE(freshPath.has_value());
  const std::string fullFolder =
      (dir / searchName(g.puz, g.pr(), *g.start, keeping()).folder).string();
  for (const unsigned int depth : {2U, 5U}) {
    INFO("saved with every level kept, stopped " << depth << " moves deep");
    LevelSizes levels;
    SlideSearch first = keeping();
    first.maxDepth = depth;
    levels.watch(first);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
    REQUIRE(first.saved);
    CHECK(first.relaxedSearch);
    const std::map<std::string, FileSnapshot> was = snapshot(fullFolder);
    SlideSearch rest = windowed();
    std::vector<std::string> said;
    rest.onLog = [&said](LogLevel, const std::string& line) { said.push_back(line); };
    levels.watch(rest);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, rest);
    REQUIRE(path.has_value());
    CHECK(std::ranges::any_of(said, [](const std::string& line) {
      return line.find(", linked to its files (no disk taken)") != std::string::npos;
    }));
    CHECK(rest.resumed);
    CHECK(rest.relaxedSearch);
    CHECK(rest.convertedFrom == fullFolder);
    CHECK(path->getMoves() == freshPath->getMoves());
    CHECK(rest.visited == fresh.visited);
    CHECK(levels.lines == freshLevels.lines);
    CHECK(snapshot(fullFolder) == was);
    std::filesystem::remove_all(dir);
  }
}

// Levels made in parts (SlideSettings::parts): a pause heard while a pass
// expands cuts the level short, as it cuts a level made at once: its
// arrangements are not counted, and the search is saved at its last whole
// level. In the first pass nothing of the level is kept; in a later one
// the passes done are, beside the state (SLIDE-PAUSE-KEEP-WORK-PLAN, group
// C). Carried on, with any number of parts (they are no part of a search's
// name), it makes that level again from its first pass, or goes on from
// the pass the pause cut, in the parts it was cut in, and goes on to the
// path of a search never stopped.
TEST_CASE("sliding: a search whose levels are made in parts is stopped in a pass and carried on",
          "[sliding][parts][resume][keepwork][parallel]") {
  const ScratchDir scratch("slideparts");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledHeartBoard(284);
  for (const unsigned int window : {0U, 3U}) {
    auto search = [&](unsigned int parts) {
      SlideSearch s = nestedSearch(3);
      s.threads = 2;
      s.window = window;
      s.parts = parts;
      return s;
    };
    SlideSearch straight = search(1);
    LevelSizes all;
    all.watch(straight);
    const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, straight);
    REQUIRE(whole.has_value());
    const unsigned int moves = whole->getMoves();
    REQUIRE(moves >= 14);
    // one saved search, however many parts its levels are made in
    const std::string name = searchName(g.puz, g.pr(), *g.start, search(1)).folder;
    CHECK(searchName(g.puz, g.pr(), *g.start, search(4)).folder == name);
    CHECK(searchName(g.puz, g.pr(), *g.start, search(0)).folder == name);

    unsigned int carriedWith = 0;
    const std::array<std::pair<unsigned int, unsigned int>, 3> stops = {
        {{2U, 0U}, {5U, 2U}, {moves - 3U, 1U}}};
    for (const auto& [depth, pass] : stops) {
      {
        INFO("window " << window << ", stopped " << depth << " moves deep in pass " << pass);
        LevelSizes levels;
        StopSource stop;
        SlideSearch first = search(3);
        first.workDir = dir.string();
        first.stop = stop.token();
        std::uint64_t at = 0;
        unsigned int most = 0;
        first.onDepth = [&](std::uint64_t deep) { at = deep; };
        first.onPart = [&](unsigned int part, unsigned int parts) {
          most = std::max(most, parts);
          if (at >= depth && part == pass) {
            stop.request(StopKind::Pause);
          }
        };
        levels.watch(first);
        CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, first).has_value());
        REQUIRE(first.outcome == SlideOutcome::Stopped);
        CHECK(first.saved);
        CHECK(first.depth == depth);
        // (the level cut short was to be made in three passes; those made
        // whole in as many as the level before had arrangements to cut by)
        CHECK(most == 3);
        CHECK(first.levelParts >= 2);
        CHECK(first.levelParts <= 3);
        // the level cut short told nothing, and its arrangements are not counted
        CHECK(levels.lines.size() == depth);
        CHECK(first.visited < straight.visited);
        // the passes done are kept beside the state, those of a later pass
        CHECK(first.partsKept == pass);
        const std::filesystem::path folder = dir / name;
        CHECK(std::filesystem::exists(folder / std::string(sliding::detail::kPartsFile)) ==
              (pass > 0));

        // carried on with its levels made at once, in other parts, as the disk asks
        const std::array<unsigned int, 4> others = {1U, 5U, 0U, 3U};
        SlideSearch second = search(others[carriedWith++ % others.size()]);
        second.threads = 3;
        second.workDir = dir.string();
        levels.watch(second);
        std::optional<unsigned int> firstPart;
        second.onPart = [&](unsigned int part, unsigned int) {
          if (!firstPart) {
            firstPart = part;
          }
        };
        const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, second);
        CHECK(second.resumed);
        // (from the pass the pause cut, in three passes as it was cut)
        CHECK(second.partsTakenUp == pass);
        if (pass > 0) {
          CHECK(firstPart == std::optional<unsigned int>(pass));
        }
        REQUIRE(path.has_value());
        CHECK(path->getMoves() == moves);
        CHECK(placesAlong(*path) == placesAlong(*whole));
        CHECK(second.visited == straight.visited);
        CHECK(second.oneWayRepeats == straight.oneWayRepeats);
        CHECK(levels.lines == all.lines);
        CHECK(std::filesystem::is_empty(dir));
      }
    }
  }
}

namespace {

// The sidecar of the passes a pause kept (SLIDE-PAUSE-KEEP-WORK-PLAN, group C).
const std::string kPartsName(sliding::detail::kPartsFile);

// A search of `kind` whose levels are made in `passes` parts, in `dir`,
// paused `depth` moves deep in pass `pass` of the move under way (onPart);
// with `lookAt`, that run's search to look at before it starts.
SlideSearch pausedInPass(const TakeUpKind& kind, const std::filesystem::path& dir,
                         unsigned int passes, unsigned int depth, unsigned int pass,
                         const std::function<void(SlideSearch&)>& lookAt = {}) {
  const GridBoard& g = *kind.board;
  StopSource stop;
  SlideSearch s = kind.make(dir);
  s.parts = passes;
  s.stop = stop.token();
  // (a level made in fewer passes is not paused: it stops after it)
  s.maxDepth = depth + 1;
  std::uint64_t at = 0;
  s.onDepth = [&](std::uint64_t deep) { at = deep; };
  s.onPart = [&, pass, depth](unsigned int part, unsigned int) {
    if (at >= depth && part == pass) {
      stop.request(StopKind::Pause);
    }
  };
  if (lookAt) {
    lookAt(s);
  }
  REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  REQUIRE(s.saved);
  REQUIRE(s.depth == depth);
  CHECK(s.levelCut);
  // (what they hear is gone with this call)
  s.onPart = {};
  s.onDepth = {};
  return s;
}

// What carrying a search of `kind` on in `dir` for a move to `depth` moves
// came to: the pass it went on from, the first and last told.
struct CarriedOne {
  SlideSearch search;
  std::vector<unsigned int> passes;
};

CarriedOne carriedOneMove(const TakeUpKind& kind, const std::filesystem::path& dir,
                          unsigned int depth, unsigned int parts,
                          const std::function<void(SlideSearch&)>& lookAt = {}) {
  const GridBoard& g = *kind.board;
  CarriedOne out{kind.make(dir), {}};
  SlideSearch& s = out.search;
  s.parts = parts;
  s.maxDepth = depth;
  s.onPart = [&out](unsigned int part, unsigned int) { out.passes.push_back(part); };
  if (lookAt) {
    lookAt(s);
  }
  REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  CHECK(s.resumed);
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  REQUIRE(s.depth == depth);
  s.onPart = {};
  return out;
}

// The move to `depth + 1` of the search of `kind`, made in `passes` parts,
// paused in each later pass in turn: the run that stops keeps the passes
// done beside a state that is the search at its last whole level, as a
// stop between two moves writes it; the run that carries it on goes on
// from the next pass, in the same parts whatever it is asked, and makes,
// set for set, the level and the visited sets of the search that made its
// levels at once, and goes on to that search's path.
void checkKeptInEveryPass(const TakeUpKind& kind, unsigned int passes, unsigned int depth) {
  INFO(kind.name << ", made in " << passes << " parts, paused " << depth << " moves deep");
  const GridBoard& g = *kind.board;
  const SavedSets before = stoppedAt(kind, depth);
  const SavedSets atOnce = stoppedAt(kind, depth + 1);
  std::optional<Separation> whole;
  {
    const ScratchDir scratch("slidekeptwhole");
    SlideSearch s = kind.make(scratch.path() / "work");
    whole = findSlidePath(g.puz, g.pr(), *g.start, s);
    REQUIRE(whole.has_value());
  }
  for (unsigned int pass = 1; pass < passes; pass++) {
    INFO("paused in pass " << pass);
    const ScratchDir scratch("slidekeptpass");
    const std::filesystem::path dir = scratch.path() / "work";
    const SlideSearch first = pausedInPass(kind, dir, passes, depth, pass);
    REQUIRE(first.partsKept == pass);
    const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, first).folder;
    CHECK(std::filesystem::exists(folder / kPartsName));
    // state.bin as ever: the search at its last whole level, the level that
    // waited for the visited sets in them (merged beside the first pass)
    {
      const SavedSets now = savedSets(folder, first.keyWidth);
      CHECK(now.depth == before.depth);
      CHECK(now.visited == before.visited);
      CHECK(now.oneWayRepeats == before.oneWayRepeats);
      CHECK(now.levels == before.levels);
      const std::array<std::set<unsigned int>, 2> in = levelsInSets(now, first.keyWidth);
      for (std::size_t end = 0; end < 2; end++) {
        for (const auto& [level, keys] : now.levels.at(end)) {
          if (level + 2 < now.depth.at(end)) {
            CHECK(in.at(end).contains(level));
          }
        }
      }
    }
    // asked for other parts: the level goes on in those it was cut in
    const CarriedOne second = carriedOneMove(kind, dir, depth + 1, passes + 2);
    CHECK(second.search.partsTakenUp == pass);
    CHECK(second.search.partsKept == 0);
    REQUIRE_FALSE(second.passes.empty());
    CHECK(second.passes.front() == pass);
    CHECK(second.passes.back() == passes - 1);
    CHECK(second.passes.size() == passes - pass);
    CHECK_FALSE(std::filesystem::exists(folder / kPartsName));
    CHECK((savedSets(folder, second.search.keyWidth) == atOnce));
    SlideSearch third = kind.make(dir);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, third);
    REQUIRE(path.has_value());
    CHECK(placesAlong(*path) == placesAlong(*whole));
    CHECK(std::filesystem::is_empty(dir));
  }
}

// The heart board, both ends with nested slides, two threads.
TakeUpKind heartKind(const GridBoard& g, unsigned int window) {
  return {window == 0 ? "the heart board" : "the heart board with a window of " +
                                                std::to_string(window),
          &g, [window](const std::filesystem::path& work) {
            SlideSearch s = nestedSearch(3);
            s.threads = 2;
            s.window = window;
            s.workDir = work.string();
            return s;
          }};
}

}  // namespace

// A pause in each later pass of a move made in parts keeps the passes done
// (SLIDE-PAUSE-KEEP-WORK-PLAN, group C), and the move carried on from the
// next comes to what the move made at once does, set for set: with every
// level kept (and the visited sets) and with a window of levels.
TEST_CASE("sliding: a pause in a later pass keeps the passes done, the level made as at once",
          "[sliding][parts][resume][keepwork][parallel]") {
  const GridBoard g = settledHeartBoard(284);
  checkKeptInEveryPass(heartKind(g, 0), 3, 6);
  checkKeptInEveryPass(heartKind(g, 3), 3, 6);
}

// The same in keys of every width, from the start alone, with loose stops,
// with every level a file and saved as the search runs, and in ranked keys,
// in four parts.
TEST_CASE("sliding: a pause in a later pass keeps the passes done, in keys of every width and "
          "more searches",
          "[sliding][parts][resume][keepwork][cells][parallel][slow]") {
  const GridBoard settled = settledBoard(37);
  const std::array<std::pair<unsigned int, SlidePacking>, 5> keys = {{
      {0, SlidePacking::Auto},
      {128, SlidePacking::Always},
      {192, SlidePacking::Never},
      {256, SlidePacking::Auto},
      {512, SlidePacking::Never},
  }};
  for (const std::pair<unsigned int, SlidePacking>& key : keys) {
    checkKeptInEveryPass(keyedKind(settled, key.first, key.second), 4, 5);
  }
  const GridBoard heart = settledHeartBoard(284);
  checkKeptInEveryPass({"the heart board from the start alone", &heart,
                        [](const std::filesystem::path& work) {
                          SlideSearch s = nestedSearch(3);
                          s.threads = 2;
                          s.oneEnd = true;
                          s.workDir = work.string();
                          return s;
                        }},
                       4, 5);
  checkKeptInEveryPass({"the heart board, every level a file, saved as it runs", &heart,
                        [](const std::filesystem::path& work) {
                          SlideSearch s = nestedSearch(3);
                          s.threads = 3;
                          s.memoryLevelBytes = 1;
                          s.autosaveFloorSeconds = 0;
                          s.autosaveEveryLevel = true;
                          s.workDir = work.string();
                          return s;
                        }},
                       4, 6);
  const GridBoard cups = cupsAndUnits(true);
  checkKeptInEveryPass({"loose stops from the start alone", &cups,
                        [](const std::filesystem::path& work) {
                          SlideSearch s = nestedSearch(3);
                          s.threads = 2;
                          s.oneEnd = true;
                          s.workDir = work.string();
                          return s;
                        }},
                       3, 2);
  const GridBoard cells = deepCellBoard(10);
  checkKeptInEveryPass({"a cell board in ranked keys", &cells,
                        [](const std::filesystem::path& work) {
                          SlideSearch s = nestedSearch(3);
                          s.ranked = true;
                          s.threads = 2;
                          s.workDir = work.string();
                          return s;
                        }},
                       3, 5);
}

// The level that waited to go into the visited sets (group P) and the
// passes a pause kept, together: a saved search stopped between two moves,
// a level waiting, beside the passes a later run's pause kept of the move
// after (what the next run would find had its stop's save not been
// written). Carried on, the move goes on from the next pass with the
// merge of the level that waited beside that pass's expansion, the first
// it runs, and comes to the level and visited sets of the move made at
// once.
TEST_CASE("sliding: the passes kept of a move go on beside the merge of the level that waited",
          "[sliding][parts][resume][keepwork][parallel]") {
  const GridBoard g = settledHeartBoard(284);
  const TakeUpKind kind = heartKind(g, 0);
  const unsigned int passes = 3;
  const unsigned int pass = 1;
  bool found = false;
  for (unsigned int depth = 5; depth <= 9 && !found; depth++) {
    INFO("stopped " << depth << " moves deep");
    const ScratchDir scratch("slidekeptwaited");
    const std::filesystem::path dir = scratch.path() / "work";
    // stopped between two moves, a level waiting
    {
      SlideSearch s = kind.make(dir);
      s.maxDepth = depth;
      REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
      REQUIRE(s.depth == depth);
    }
    const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, kind.make(dir)).folder;
    const std::filesystem::path between = scratch.path() / "between";
    std::filesystem::copy(folder, between, std::filesystem::copy_options::recursive);
    // the move after, paused in a later pass, the level that waited merged
    // in its first
    SlideLog log;
    const SlideSearch paused =
        pausedInPass(kind, dir, passes, depth, pass, [&](SlideSearch& s) { log.watch(s); });
    if (!log.says(" What waited to go into them goes in beside the first move (the ")) {
      continue;
    }
    found = true;
    REQUIRE(paused.partsKept == pass);
    // the state of the stop between the moves, with what the pause kept
    // beside it (its files numbered after the state's)
    for (const auto& e : std::filesystem::directory_iterator(folder)) {
      const std::filesystem::path name = e.path().filename();
      if (!std::filesystem::exists(between / name)) {
        std::filesystem::copy_file(e.path(), between / name);
      }
    }
    std::filesystem::remove_all(folder);
    std::filesystem::rename(between, folder);
    REQUIRE(std::filesystem::exists(folder / kPartsName));
    SlideLog carriedLog;
    MergeCount merges;
    const CarriedOne carried = carriedOneMove(kind, dir, depth + 1, 0, [&](SlideSearch& s) {
      carriedLog.watch(s);
      merges.watch(s);
      // (watch's onDepth: the moves are counted by it)
    });
    CHECK(carried.search.partsTakenUp == pass);
    REQUIRE_FALSE(carried.passes.empty());
    CHECK(carried.passes.front() == pass);
    CHECK(carriedLog.says(" What waited to go into them goes in beside the first move (the "));
    CHECK(carriedLog.says("What waited to go into the visited sets of the saved search went in "
                          "beside move " + std::to_string(depth + 1) + ", in "));
    CHECK(merges.takingUp == 0);
    CHECK(merges.firstMove > 0);
    CHECK((savedSets(folder, carried.search.keyWidth) == stoppedAt(kind, depth + 1)));
    // every level older than an end's newest two is in its sets but the one
    // the move pushed out of them
    const std::array<std::set<unsigned int>, 2> in =
        levelsInSets(savedSets(folder, carried.search.keyWidth), carried.search.keyWidth);
    CHECK(in.at(0).size() + in.at(1).size() > 0);
  }
  CHECK(found);
}

// What a pause kept is dropped, and the level made again from its first
// pass, to the same levels, where it cannot be taken up: a sidecar cut
// short, of a later version (D.3's), naming a part that is gone or not
// whole, or of a level the state does not name (another stop's); and what
// it names, and the sidecar, are deleted as the leftovers of the stopped
// run, as a build without it deletes them. A switch that makes another
// search of the saved one (a window of levels) drops them too, the saved
// search's state and levels left as they were.
TEST_CASE("sliding: the passes a pause kept are dropped where they cannot be taken up",
          "[sliding][parts][resume][keepwork][window][parallel]") {
  const GridBoard g = settledHeartBoard(284);
  const TakeUpKind kind = heartKind(g, 0);
  const unsigned int passes = 3;
  const unsigned int depth = 6;
  const SavedSets atOnce = stoppedAt(kind, depth + 1);
  // the parts' files a sidecar names
  const auto partsOf = [](const std::filesystem::path& folder) {
    sliding::detail::SavedParts p;
    REQUIRE(sliding::detail::readSavedParts(folder, p));
    std::vector<std::filesystem::path> files;
    for (const auto& part : p.parts) {
      files.push_back(folder / part.first);
    }
    return files;
  };
  // what is done to the folder, and whether the sidecar is found and told
  // as not taken up
  struct Spoilt {
    std::string what;
    std::function<void(const std::filesystem::path&)> spoil;
    bool told = true;
  };
  const std::vector<Spoilt> spoilt = {
          {"a sidecar cut short",
           [](const std::filesystem::path& folder) {
             std::filesystem::resize_file(
                 folder / kPartsName, std::filesystem::file_size(folder / kPartsName) - 3);
           }},
          {"a sidecar of a later version",
           [](const std::filesystem::path& folder) {
             std::fstream f(folder / kPartsName, std::ios::in | std::ios::out | std::ios::binary);
             f.seekp(7);
             f.put('2');
           }},
          {"a part gone",
           [&](const std::filesystem::path& folder) {
             std::filesystem::remove(partsOf(folder).back());
           }},
          {"a part cut short",
           [&](const std::filesystem::path& folder) {
             const std::filesystem::path part = partsOf(folder).front();
             std::filesystem::resize_file(part, std::filesystem::file_size(part) / 2);
           }},
          {"another level's",
           [&](const std::filesystem::path& folder) {
             sliding::detail::SavedParts p;
             REQUIRE(sliding::detail::readSavedParts(folder, p));
             p.curKeys++;
             REQUIRE(sliding::detail::writeSavedParts(folder, p));
           }},
          {"no sidecar, as a build without it leaves the parts",
           [](const std::filesystem::path& folder) {
             std::filesystem::remove(folder / kPartsName);
           },
           false},
      };
  for (const Spoilt& s : spoilt) {
    INFO(s.what);
    const ScratchDir scratch("slidekeptdropped");
    const std::filesystem::path dir = scratch.path() / "work";
    const SlideSearch first = pausedInPass(kind, dir, passes, depth, 2);
    REQUIRE(first.partsKept == 2);
    const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, first).folder;
    const std::vector<std::filesystem::path> parts = partsOf(folder);
    REQUIRE_FALSE(parts.empty());
    s.spoil(folder);
    SlideLog log;
    const CarriedOne carried =
        carriedOneMove(kind, dir, depth + 1, passes, [&](SlideSearch& s) { log.watch(s); });
    CHECK(carried.search.partsTakenUp == 0);
    REQUIRE_FALSE(carried.passes.empty());
    CHECK(carried.passes.front() == 0);
    CHECK(log.says("the level is made again from its first pass") == s.told);
    CHECK_FALSE(std::filesystem::exists(folder / kPartsName));
    for (const std::filesystem::path& part : parts) {
      CHECK_FALSE(std::filesystem::exists(part));
    }
    CHECK((savedSets(folder, carried.search.keyWidth) == atOnce));
  }
  {
    // the search's sets all in memory until the stop: its save writes them,
    // and the first write fails, once (the tests' full disk); saved again
    // without the passes, it is
    INFO("a save that fits only without them");
    const ScratchDir scratch("slidekeptnoroom");
    const std::filesystem::path dir = scratch.path() / "work";
    const SlideSearch first = pausedInPass(kind, dir, passes, depth, 1, [](SlideSearch& s) {
      s.failWriteAt = 1;
      s.failWriteOnce = true;
    });
    CHECK(first.savedAsStopped);
    CHECK(first.partsKept == 0);
    const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, first).folder;
    CHECK_FALSE(std::filesystem::exists(folder / kPartsName));
    const CarriedOne carried = carriedOneMove(kind, dir, depth + 1, passes);
    CHECK(carried.search.partsTakenUp == 0);
    REQUIRE_FALSE(carried.passes.empty());
    CHECK(carried.passes.front() == 0);
    CHECK((savedSets(folder, carried.search.keyWidth) == atOnce));
  }
  {
    INFO("a switch to a window of levels");
    const ScratchDir scratch("slidekeptswitch");
    const std::filesystem::path dir = scratch.path() / "work";
    const SlideSearch first = pausedInPass(kind, dir, passes, depth, 1);
    REQUIRE(first.partsKept == 1);
    const std::filesystem::path folder = dir / searchName(g.puz, g.pr(), *g.start, first).folder;
    const std::vector<std::filesystem::path> parts = partsOf(folder);
    const SavedSets was = savedSets(folder, first.keyWidth);
    // (made, and stopped at once: the saved search is left for now)
    SlideSearch windowed = kind.make(dir);
    windowed.window = 3;
    windowed.windowFromSaved = true;
    windowed.maxDepth = depth;
    REQUIRE_FALSE(findSlidePath(g.puz, g.pr(), *g.start, windowed).has_value());
    CHECK(windowed.resumed);
    CHECK_FALSE(windowed.convertedFrom.empty());
    REQUIRE(std::filesystem::exists(folder / "state.bin"));
    CHECK_FALSE(std::filesystem::exists(folder / kPartsName));
    for (const std::filesystem::path& part : parts) {
      CHECK_FALSE(std::filesystem::exists(part));
    }
    CHECK((savedSets(folder, first.keyWidth) == was));
  }
}

namespace {

// What searches whose parts are left to the disk came to, on disks of
// several sizes (partsByDisk).
struct DiskTally {
  // disks on which the search met with every level made at once
  int atOnce = 0;
  // disks on which the search met with a level made in parts, and those of
  // them on which a search with every level made at once stopped for the disk
  int inParts = 0;
  int further = 0;
  // disks too small for the most parts
  int stopped = 0;
  unsigned int mostParts = 0;
};

// A search with a window of levels, its levels in files, on one thread
// (the same files, byte for byte, every run), once with every level made at
// once on the disk as it is, then with its parts left to the disk
// (SlideSettings::parts 0) on pretended disks (SlideSearch::pretendDiskBytes)
// of so many percent of what the first took at its most: `fixed` with the
// need of a level taken to be the fixed share the search goes by until it
// has measured one, `measured` with the need measured on the levels before,
// small as they are. On every disk the search meets as the first did, level
// for level, or stops for the disk, saved, and is carried on to the same
// meeting once the disk has room.
void partsByDisk(const std::vector<unsigned int>& fixed, const std::vector<unsigned int>& measured,
                 DiskTally& fixedTally, DiskTally& measuredTally) {
  const ScratchDir scratch("slideauto");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledHeartBoard(284);
  bool measure = false;
  auto search = [&](unsigned int parts) {
    SlideSearch s = nestedSearch(3);
    s.threads = 1;
    s.window = 3;
    s.meetingOnly = true;
    s.parts = parts;
    s.workDir = dir.string();
    s.memoryLevelBytes = 1;
    if (measure) {
      s.measureLevelBytes = 1;
    }
    s.diskReserve = 0;
    return s;
  };
  SlideSearch straight = search(1);
  LevelSizes all;
  all.watch(straight);
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, straight).has_value());
  REQUIRE(straight.outcome == SlideOutcome::Met);
  REQUIRE(straight.meeting.has_value());
  const SlideMeeting met = *straight.meeting;
  const auto n = static_cast<unsigned int>(g.places.size());
  REQUIRE(straight.diskBytes > 0);
  CHECK(straight.levelParts == 1);
  // (its levels are too small to be measured unless told)
  CHECK(straight.levelWorkRatio == 0);

  auto same = [&](const SlideSearch& s, const LevelSizes* levels) {
    REQUIRE(s.outcome == SlideOutcome::Met);
    REQUIRE(s.meeting.has_value());
    CHECK(s.meeting->fromStart == met.fromStart);
    CHECK(s.meeting->fromGoal == met.fromGoal);
    CHECK(placesOf(s.meeting->board, n) == placesOf(met.board, n));
    CHECK(s.visited == straight.visited);
    CHECK(s.oneWayRepeats == straight.oneWayRepeats);
    if (levels != nullptr) {
      CHECK(levels->lines == all.lines);
    }
    CHECK(std::filesystem::is_empty(dir));
  };

  for (std::size_t i = 0; i < fixed.size() + measured.size(); i++) {
    measure = i >= fixed.size();
    const unsigned int percent = measure ? measured[i - fixed.size()] : fixed[i];
    DiskTally& t = measure ? measuredTally : fixedTally;
    INFO("a disk of " << percent << "% of what the search takes at its most, the need "
                      << (measure ? "measured" : "not measured"));
    const std::uint64_t disk = straight.diskBytes * percent / 100;
    SlideSearch left = search(0);
    left.pretendDiskBytes = disk;
    std::string partsLine;
    left.onLog = [&partsLine](LogLevel level, const std::string& text) {
      if (level == LogLevel::Debug && text.find("the next may take") != std::string::npos &&
          text.find(" parts (") != std::string::npos) {
        partsLine = text;
      }
    };
    LevelSizes levels;
    levels.watch(left);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, left).has_value());
    CHECK(left.levelParts <= kSlideAutoParts);
    t.mostParts = std::max(t.mostParts, left.levelParts);
    if (left.outcome == SlideOutcome::Met) {
      same(left, &levels);
      CHECK((left.levelWorkRatio > 1) == measure);
      if (left.levelParts == 1) {
        t.atOnce++;
      } else {
        t.inParts++;
        // the log said what a level to come may take, in how many parts
        CHECK_FALSE(partsLine.empty());
        // the same disk with every level made at once
        SlideSearch once = search(1);
        once.pretendDiskBytes = disk;
        CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, once).has_value());
        if (once.outcome == SlideOutcome::Disk) {
          t.further++;
          CHECK(once.saved);
          std::filesystem::remove_all(dir);
        } else {
          same(once, nullptr);
        }
      }
      continue;
    }
    // no room for the most parts either: stopped, saved, and carried on to
    // the same meeting once the disk has room (the level a search stops for
    // the disk after is not told as a level)
    REQUIRE(left.outcome == SlideOutcome::Disk);
    t.stopped++;
    CHECK(left.saved);
    CHECK(left.diskHeldToFree);
    CHECK(left.error.find("The disk is nearly full") != std::string::npos);
    SlideSearch room = search(0);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, room).has_value());
    CHECK(room.resumed);
    CHECK(room.levelParts == 1);
    same(room, nullptr);
  }
}

}  // namespace

// Left to the disk (SlideSettings::parts 0), a level is made at once while
// the disk has room for what that takes, in the fewest parts that fit when
// it has not, and the search stops for the disk, saved, only when the most
// parts do not fit either: a disk that stops a search whose levels are made
// at once carries one further whose parts are left to it.
TEST_CASE("sliding: left to the disk, a level is made in as many parts as its room asks for",
          "[sliding][parts][resume]") {
  // the need not measured (the fixed share: five times a level at once)
  // measured, on levels made at once and in parts: whatever the files of so
  // small a search come to, the same meeting or a search saved
  DiskTally fixed;
  DiskTally measured;
  partsByDisk({140U, 110U, 60U}, {120U}, fixed, measured);
  CHECK(fixed.atOnce == 1);
  CHECK(fixed.inParts == 1);
  CHECK(fixed.further == 1);
  CHECK(fixed.stopped == 1);
  CHECK(fixed.mostParts > 1);
  CHECK(measured.atOnce + measured.inParts + measured.stopped == 1);
}

// The same on disks from one and a half times what the search takes at its
// most with every level made at once down to a fifth of it.
TEST_CASE("sliding: left to the disk, a level is made in as many parts as its room asks for, "
          "more disks",
          "[sliding][parts][resume][slow]") {
  std::vector<unsigned int> percents;
  for (unsigned int percent = 150; percent >= 20; percent -= 10) {
    percents.push_back(percent);
  }
  DiskTally fixed;
  DiskTally measuredNeed;
  partsByDisk(percents, percents, fixed, measuredNeed);
  for (const bool measured : {false, true}) {
    const DiskTally& t = measured ? measuredNeed : fixed;
    WARN("parts left to the disk, the need " << (measured ? "measured" : "not measured") << ": "
                                             << t.inParts << " disks searched in parts (the most "
                                             << t.mostParts << "), " << t.further
                                             << " of them further than with every level at once, "
                                             << t.stopped << " too small");
    CHECK(t.atOnce >= 1);
    CHECK(t.inParts >= 1);
    CHECK(t.further >= 1);
    CHECK(t.stopped >= 3);
    CHECK(t.mostParts > 1);
  }
}

namespace {

// A search with nested slides from both ends that keeps every level, its
// levels in files under `dir`, on one thread (the same files every run),
// its parts as asked (0, the default: as the disk needs).
SlideSearch keptOnDisk(const std::filesystem::path& dir, unsigned int parts) {
  SlideSearch s = nestedSearch(3);
  s.threads = 1;
  s.parts = parts;
  s.workDir = dir.string();
  s.memoryLevelBytes = 1;
  s.diskReserve = 0;
  return s;
}

// The keys of every level of the saved search in `folder` that keeps every
// level, of each end (the start end's first) by level.
std::array<std::vector<std::vector<std::uint64_t>>, 2> savedLevelKeys(
    const std::filesystem::path& folder) {
  const std::array<std::vector<std::filesystem::path>, 2> files = savedLevelFiles(folder);
  std::array<std::vector<std::vector<std::uint64_t>>, 2> out;
  for (std::size_t end = 0; end < 2; end++) {
    for (const std::filesystem::path& f : files.at(end)) {
      out.at(end).push_back(relaxedKeysOf(f));
    }
  }
  return out;
}

// The level files of a search's folder, by name, each with its bytes.
std::map<std::string, std::string> levelFilesOf(const std::filesystem::path& folder) {
  std::map<std::string, std::string> out;
  for (const auto& e : std::filesystem::recursive_directory_iterator(folder)) {
    if (e.is_regular_file() && e.path().extension() == ".keys") {
      std::ifstream in(e.path(), std::ios::binary);
      std::ostringstream bytes;
      bytes << in.rdbuf();
      out[std::filesystem::relative(e.path(), folder).string()] = bytes.str();
    }
  }
  return out;
}

// What a level made in parts for the disk told (SlideSearch::partsTell) as
// its first pass began.
struct PartsTold {
  unsigned int parts = 0;
  unsigned int side = 0;
  unsigned int level = 0;
  std::uint64_t freeBytes = 0;
  std::uint64_t needBytes = 0;
  unsigned int passes = 0;
};

}  // namespace

// Every search's parts are left to the disk by default (docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, stage 1), the search that keeps every level too,
// whose need counts the merge into its visited sets. On disks that stop it
// with every level made at once (of so many tenths of what that takes at
// its most), it goes further in parts: on the largest, to its end, with the
// same levels, the same arrangements visited and the same path, with and
// without an offload folder; on a smaller one to a later disk stop, its
// saved levels key for key those of the search with room stopped there,
// under the same name. Each level made in parts is told while it is made
// (partsTell, the log), with the free space it had and what making it at
// once would need.
TEST_CASE("sliding: a search that keeps every level goes on in parts where the disk would stop "
          "it",
          "[sliding][parts][resume]") {
  const ScratchDir scratch("slidekeptparts");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledHeartBoard(284);
  // with room, every level at once
  SlideSearch once = keptOnDisk(dir, 1);
  LevelSizes all;
  all.watch(once);
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, once);
  REQUIRE(whole.has_value());
  REQUIRE(once.outcome == SlideOutcome::Found);
  REQUIRE(once.diskBytes > 0);
  REQUIRE(once.keyWidth == 64);
  REQUIRE(all.fromGoal());
  CHECK(once.levelParts == 1);

  std::uint64_t toEnd = 0;
  bool compared = false;
  for (unsigned int tenths = 13; tenths >= 2 && (toEnd == 0 || !compared); tenths--) {
    const std::uint64_t bytes = once.diskBytes * tenths / 10;
    INFO("a disk of " << tenths << " tenths of what the search takes at its most");
    SlideSearch stopped = keptOnDisk(dir, 1);
    stopped.pretendDiskBytes = bytes;
    (void)findSlidePath(g.puz, g.pr(), *g.start, stopped);
    discardSaved(g.puz, g.pr(), dir.string());
    if (stopped.outcome != SlideOutcome::Disk) {
      continue;
    }
    CHECK(stopped.saved);
    SlideSearch left = keptOnDisk(dir, 0);
    left.pretendDiskBytes = bytes;
    SlidePartsProgress told;
    left.partsTell = &told;
    std::vector<PartsTold> seen;
    left.onPart = [&](unsigned int pass, unsigned int passes) {
      if (pass == 0) {
        seen.push_back({told.parts.load(), told.side.load(), told.level.load(),
                        told.freeBytes.load(), told.needBytes.load(), passes});
      }
    };
    int logged = 0;
    left.onLog = [&logged](LogLevel level, const std::string& text) {
      if (level == LogLevel::Info && text.find(" parts: the disk is tight (") != std::string::npos) {
        logged++;
      }
    };
    LevelSizes levels;
    levels.watch(left);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, left);
    // (where the stop's need, reckoned from the level just made, was more
    // than the level made next took, that level is made at once)
    CHECK((left.outcome == SlideOutcome::Found || left.depth > stopped.depth));
    if (left.levelParts <= 1) {
      discardSaved(g.puz, g.pr(), dir.string());
      continue;
    }
    CHECK(left.levelParts <= kSlideAutoParts);
    REQUIRE_FALSE(seen.empty());
    CHECK(logged >= static_cast<int>(seen.size()));
    for (const PartsTold& t : seen) {
      CHECK(t.parts > 1);
      CHECK(t.parts <= kSlideAutoParts);
      CHECK(t.passes <= t.parts);
      CHECK(t.side <= 1);
      CHECK(t.level >= 1);
      CHECK(t.freeBytes <= bytes);
      CHECK(t.needBytes > t.freeBytes);
    }
    // (told only while the level is made)
    CHECK(told.parts.load() == 0);
    if (left.outcome == SlideOutcome::Found) {
      REQUIRE(path.has_value());
      CHECK(levels.lines == all.lines);
      CHECK(left.visited == once.visited);
      CHECK(placesAlong(*path) == placesAlong(*whole));
      CHECK(std::filesystem::is_empty(dir));
      if (toEnd == 0) {
        toEnd = bytes;
      }
      continue;
    }
    REQUIRE(left.outcome == SlideOutcome::Disk);
    REQUIRE(left.saved);
    if (compared) {
      discardSaved(g.puz, g.pr(), dir.string());
      continue;
    }
    // its saved levels, those of the search with room stopped as deep
    const std::filesystem::path roomy = scratch.path() / "roomy";
    SlideSearch atOnce = keptOnDisk(roomy, 1);
    atOnce.maxDepth = static_cast<unsigned int>(left.depth);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, atOnce).has_value());
    REQUIRE(atOnce.outcome == SlideOutcome::Stopped);
    REQUIRE(atOnce.saved);
    const std::string name = searchName(g.puz, g.pr(), *g.start, atOnce).folder;
    CHECK(searchName(g.puz, g.pr(), *g.start, left).folder == name);
    const auto made = savedLevelKeys(roomy / name);
    CHECK(made[0].size() + made[1].size() == left.depth + 2);
    CHECK(savedLevelKeys(dir / name) == made);
    discardSaved(g.puz, g.pr(), roomy.string());
    discardSaved(g.puz, g.pr(), dir.string());
    compared = true;
  }
  CHECK(compared);
  REQUIRE(toEnd != 0);

  // with an offload folder on that disk: the same levels and path (parts
  // first, then the folder, which may leave room for every level at once)
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  SlideSearch moved = keptOnDisk(dir, 0);
  moved.pretendDiskBytes = toEnd;
  moved.offload.dir = off.string();
  moved.offload.sameDiskOk = true;
  LevelSizes levels;
  levels.watch(moved);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, moved);
  REQUIRE(moved.outcome == SlideOutcome::Found);
  REQUIRE(path.has_value());
  CHECK(levels.lines == all.lines);
  CHECK(placesAlong(*path) == placesAlong(*whole));
  CHECK(std::filesystem::is_empty(dir));
}

// With room, a search whose parts are left to the disk (the default) makes
// every level at once, says nothing of parts, and writes the same level
// files, byte for byte, as one with every level made at once by number
// (--slide-parts 1).
TEST_CASE("sliding: with room parts left to the disk make the same files as every level at once",
          "[sliding][parts][resume]") {
  const ScratchDir scratch("slideroomparts");
  const GridBoard g = settledBoard(37);
  std::array<std::map<std::string, std::string>, 2> files;
  std::array<std::vector<std::string>, 2> lines;
  for (const unsigned int parts : {1U, 0U}) {
    const std::filesystem::path dir = scratch.path() / ("parts" + std::to_string(parts));
    SlideSearch s = keptOnDisk(dir, parts);
    s.maxDepth = 12;
    SlidePartsProgress told;
    s.partsTell = &told;
    bool toldParts = false;
    s.onPart = [&toldParts](unsigned int, unsigned int) { toldParts = true; };
    s.onLog = [&toldParts](LogLevel, const std::string& text) {
      toldParts = toldParts || text.find(" parts: the disk is tight (") != std::string::npos;
    };
    LevelSizes levels;
    levels.watch(s);
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
    REQUIRE(s.outcome == SlideOutcome::Stopped);
    REQUIRE(s.saved);
    CHECK(s.levelParts == 1);
    CHECK_FALSE(toldParts);
    const std::size_t at = parts == 0 ? 1 : 0;
    files.at(at) = levelFilesOf(dir / searchName(g.puz, g.pr(), *g.start, s).folder);
    lines.at(at) = levels.lines;
    discardSaved(g.puz, g.pr(), dir.string());
  }
  CHECK(files[0].size() >= 12);
  CHECK(files[0] == files[1]);
  CHECK(lines[0] == lines[1]);
}

// Efficiency mode (SlidingOptions::efficiency) through the session: a solve
// paused with it off is told as saved so (pendingSavedAs), and Continue
// with the mode and windowFromSaved carries its saved search on as the
// mode's own search, the relaxed puzzle's, in a folder of that search's
// name (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 3); the saved search is
// left as it is, and may be carried on as it was all the while. The
// carried-on search is told as the mode's from then on, and goes on from
// the move it was carried on at (stage 4), with the mode alone too; the
// search that keeps every level carried on as it was finds the fewest
// moves, and the solve's end leaves no saved search. Carried on in the
// mode to its end, the solve finds a path of the board. Paused by the depth
// limit: a Stopped search the session takes for a save point's cut.
TEST_CASE("sliding session: a paused solve is carried on in Efficiency mode from its saved search",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_efficiency_continue");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = deepCellBoard(10);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  // (stage 11) the paused search in ranked keys, as a solve saves it by
  // default (switched in one pass), and in the keys of before (the sorted
  // rewrite)
  const bool packedKeys = GENERATE(false, true);
  INFO((packedKeys ? "paused in the keys of before" : "paused in ranked keys"));
  o.sliding.packedKeys = packedKeys;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  const auto moves = [&]() {
    REQUIRE(pr.getNumberOfSavedSolutions() == 1);
    const Separation* path = pr.getSavedSolution(0).getDisassembly();
    REQUIRE(path != nullptr);
    return path->getMoves();
  };

  // the mode's settings, and none without nested slides or a grid
  const SlideSettings set = slideSettingsFor(efficient.sliding, 0);
  CHECK(set.window == kSlideEfficiencyWindow);
  CHECK(set.ranked);
  CHECK(set.relaxed);
  CHECK(set.parts == 0);
  CHECK(set.wallExtra == 1);
  // asked to begin from a saved search, the same search: the relaxed puzzle's
  CHECK(slideSettingsFor(fromSaved.sliding, 0).relaxed);
  CHECK(namesDiffer(slideNaming(fromSaved.sliding, 3), slideNaming(efficient.sliding, 3)).empty());
  SolveOptions flat = efficient;
  flat.sliding.nested = false;
  flat.sliding.grid = 0;
  CHECK_FALSE(efficiencyApplies(flat.sliding, 3));
  flat.sliding.nested = true;
  CHECK_FALSE(efficiencyApplies(flat.sliding, 0));
  CHECK(efficiencyApplies(flat.sliding, 3));
  flat.sliding.nested = false;
  SolveOptions flatOff = flat;
  flatOff.sliding.efficiency = false;
  CHECK(namesDiffer(slideNaming(flat.sliding, 3), slideNaming(flatOff.sliding, 3)).empty());
  CHECK_FALSE(namesDiffer(slideNaming(efficient.sliding, 3), slideNaming(o.sliding, 3)).empty());
  CHECK(slideSettingsFor(flat.sliding, 3).window == 0);
  SolveOptions own = efficient;
  own.sliding.window = 4;
  own.sliding.parts = 2;
  CHECK(slideSettingsFor(own.sliding, 3).window == 4);
  CHECK(slideSettingsFor(own.sliding, 3).parts == 2);
  // (how many levels of the saved search are taken along names no search)
  SolveOptions thicker = fromSaved;
  thicker.sliding.wallExtra = 3;
  CHECK(namesDiffer(slideNaming(thicker.sliding, 3), slideNaming(fromSaved.sliding, 3)).empty());

  // every level kept, from the first move: the moves to compare with
  {
    const std::unique_ptr<SolveSession> s = std::make_unique<SolveSession>(g.puz, pr, o);
    REQUIRE(s->start().has_value());
    s->wait();
    REQUIRE(s->state() == SolveState::Finished);
  }
  const unsigned int fewest = moves();
  REQUIRE(fewest >= 10);
  pr.removeAllSolutions();

  SolveOptions stop = o;
  stop.sliding.maxDepth = 4;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
  const std::string full = savedFolders(g.puz, pr, dir.string()).front();
  CHECK(stateMagic(full) == "BTSLSV02");
  {
    // in ranked keys by default, under the ranked search's name
    REQUIRE(pr.getPending().size() == 1);
    SlideSearch named = nestedSearch(3);
    named.ranked = !packedKeys;
    const SlideSearchName name = searchName(g.puz, pr, pr.getPending().front().assembly, named);
    CHECK(name.rankedKeys == !packedKeys);
    CHECK(std::filesystem::path(full).filename().string() == name.folder);
    // told to Continue the same either way, with the room of its switch:
    // the levels' bytes alone for one pass
    const SlideCarryPlan plan = pendingCarryPlan(g.puz, pr, o.sliding);
    CHECK(plan.carryOn == SlideCarryOn::Relaxed);
    CHECK(plan.from == full);
    CHECK((plan.room == plan.bytes) == !packedKeys);
  }
  const std::map<std::string, FileSnapshot> was = snapshot(full);
  CHECK(pendingSavedAs(g.puz, pr, efficient.sliding) == SlideSavedAs::Full);
  CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::Full);
  // the mode is told as the mode; asked to carry the saved search on, the
  // options name it
  const std::string refused = s.resumeRefusal(efficient);
  CHECK(refused.find("(Efficiency mode)") != std::string::npos);
  CHECK(refused.find("window") == std::string::npos);
  CHECK(refused.find("relaxed") == std::string::npos);
  CHECK(s.resumeRefusal(fromSaved).empty());
  CHECK(s.resumeRefusal(o).empty());

  // carried on, and a level made: the first of one of its ends
  SolveOptions aLevel = fromSaved;
  aLevel.sliding.maxDepth = 5;
  REQUIRE(s.setOptions(aLevel).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  const std::vector<LogLine> log = s.takeLog();
  CHECK(std::ranges::any_of(log, [](const LogLine& l) {
    return l.text.find("is carried on as the relaxed puzzle's search with a window of 3 levels "
                       "in ") != std::string::npos &&
           l.text.find(", from move 4: ") != std::string::npos;
  }));
  CHECK_FALSE(std::ranges::any_of(log, [](const LogLine& l) {
    return l.text.find("written again in ranked keys") != std::string::npos;
  }));
  CHECK(std::ranges::count_if(log, [](const LogLine& l) {
          return l.text.find(" end made after it was carried on from ") != std::string::npos &&
                 l.text.find(" moves deep was looked up, every arrangement of it, in ") !=
                     std::string::npos;
        }) == 1);
  CHECK(s.note().empty());
  const std::vector<std::string> both = savedFolders(g.puz, pr, dir.string());
  REQUIRE(both.size() == 2);
  CHECK(std::ranges::find(both, full) != both.end());
  const std::string carried = both[0] == full ? both[1] : both[0];
  CHECK(stateMagic(carried) == "BTSLSV08");
  CHECK(snapshot(full) == was);
  {
    // What the list of changes since the save tells of the two (changes
    // since save, stage 4; savedSummary): both folders, every file of
    // theirs, and the deeper search's depth, the search made a level on.
    const SlideSaved all = savedSummary(g.puz, pr, dir.string());
    CHECK(all.folders == both);
    CHECK(all.offloaded == 0);
    std::uint64_t bytes = 0;
    for (const std::string& folder : both) {
      for (const auto& e : std::filesystem::directory_iterator(folder)) {
        bytes += e.file_size();
      }
    }
    CHECK(all.bytes == bytes);
    CHECK(all.depth[0] + all.depth[1] == 5);
    CHECK(all.bothEnds);
  }
  {
    // Saved Search Found (foundSaved) of options that name neither: the
    // search found told alone, its own folder, disk and depth, never the
    // other's (Audit B's finding 5: the problem's summary of both was told)
    const auto ownBytes = [](const std::string& folder) {
      std::uint64_t bytes = 0;
      for (const auto& e : std::filesystem::directory_iterator(folder)) {
        bytes += e.file_size();
      }
      return bytes;
    };
    // a full search keeping every level: the relaxed puzzle's window, the
    // newest of the two (as Continue with optimized paths takes it up), its
    // folder alone
    SolveOptions fullSearch = o;
    fullSearch.sliding.grid = 0;
    fullSearch.sliding.optimizedPaths = false;
    const std::optional<SlideFound> newest = foundSaved(g.puz, pr, fullSearch.sliding);
    REQUIRE(newest.has_value());
    CHECK(newest->type == SlideSearchType::Relaxed);
    CHECK(newest->folders == std::vector<std::string>{carried});
    CHECK(savedSummaryOf(newest->folders).bytes == ownBytes(carried));
    // the relaxed puzzle with vertical moves, newest moves only: the
    // relaxed puzzle's window is found, 5 moves deep, without the other
    SolveOptions vertical = efficient;
    vertical.sliding.verticalMoves = true;
    const std::optional<SlideFound> window = foundSaved(g.puz, pr, vertical.sliding);
    REQUIRE(window.has_value());
    CHECK(window->type == SlideSearchType::Relaxed);
    CHECK(window->storage == SlideSavedAs::Efficiency);
    CHECK(window->folders == std::vector<std::string>{carried});
    const SlideSaved windowSaved = savedSummaryOf(window->folders);
    CHECK(windowSaved.folders == std::vector<std::string>{carried});
    CHECK(windowSaved.depth[0] + windowSaved.depth[1] == 5);
    CHECK(windowSaved.bytes == ownBytes(carried));
  }
  CHECK(pr.getPending().size() == 1);
  // the mode's own search from here on
  CHECK(pendingSavedAs(g.puz, pr, efficient.sliding) == SlideSavedAs::Efficiency);
  CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::Efficiency);
  CHECK(s.resumeRefusal(efficient).empty());
  CHECK(s.resumeRefusal(fromSaved).empty());
  // and the search that keeps every level may be carried on as it was
  CHECK(s.resumeRefusal(o).empty());
  // with the mode alone it goes on: two levels more
  SolveOptions further = efficient;
  further.sliding.maxDepth = 7;
  REQUIRE(s.setOptions(further).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  CHECK(s.note().empty());
  CHECK(savedFolders(g.puz, pr, dir.string()) == both);
  CHECK(stateMagic(carried) == "BTSLSV08");
  {
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    CHECK(st.side[0].depth + st.side[1].depth == 7);
    CHECK(st.side[0].carriedFrom + st.side[1].carriedFrom == 4);
  }
  CHECK(snapshot(full) == was);
  CHECK(pendingSavedAs(g.puz, pr, efficient.sliding) == SlideSavedAs::Efficiency);

  REQUIRE(s.setOptions(o).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(moves() == fewest);
  CHECK(s.note().empty());
  CHECK(s.slideRelaxedPaths().paths == 0);
  // a finished solve leaves no saved search of its problem
  CHECK(savedFolders(g.puz, pr, dir.string()).empty());

  // Carried on in the mode to its end: the ends meet, the path is made of
  // its halves on the board, and nothing stays saved.
  pr.removeAllSolutions();
  {
    SolveSession again(g.puz, pr, stop);
    REQUIRE(again.start().has_value());
    again.wait();
    REQUIRE(again.state() == SolveState::Paused);
    REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
    const std::string paused = savedFolders(g.puz, pr, dir.string()).front();
    const std::uint64_t pausedBytes = savedFullIn(paused).freeable();
    REQUIRE(again.setOptions(fromSaved).has_value());
    REQUIRE(again.resume().has_value());
    again.wait();
    INFO(again.note());
    const std::vector<LogLine> told = again.takeLog();
    for (const LogLine& l : told) {
      UNSCOPED_INFO(l.text);
    }
    REQUIRE(again.state() == SolveState::Finished);
    // (the board's fewest: this board's relaxed puzzle takes as many)
    CHECK(moves() == fewest);
    CHECK(again.slideRelaxedPaths().paths == 1);
    CHECK(again.slideRelaxedPaths().carriedFrom == 4);
    CHECK(again.slideRelaxedPaths().addedMoves == 0);
    CHECK(savedFolders(g.puz, pr, dir.string()).empty());
    // (stage 5) the fewest moves: no note of them; the log says how they
    // are known, and what was visited before the move it was carried on
    // from. (Stage 6b) The note says that the paused search was deleted on
    // the way, no longer needed.
    CHECK(again.note() == "The search that kept every level (" + sliding::bytesText(pausedBytes) +
                              " in " + paused + ") is no longer needed and was deleted.");
    CHECK(again.progress().slideFreedFolder == paused);
    CHECK(again.progress().slideFreedBytes == pausedBytes);
    const std::string f = std::to_string(fewest);
    CHECK(std::ranges::any_of(told, [&](const LogLine& l) {
      return l.text.starts_with("A start layout slides to the goal in " + f + " moves (") &&
             l.text.find(" of them before move 4, with every stop told apart); carried on from "
                         "move 4 as the relaxed puzzle: the board's fewest moves are at least " +
                         f + ", and this solution has " + f + ": the fewest moves).") !=
                 std::string::npos;
    }));
    CHECK_FALSE(std::ranges::any_of(told, [](const LogLine& l) {
      return l.text.find("moves in the relaxed puzzle") != std::string::npos ||
             l.text.find("The relaxed puzzle's goal is") != std::string::npos;
    }));
  }
  std::filesystem::remove_all(dir);
}

// A solve carried on in Efficiency mode as the relaxed puzzle's whose path
// has more moves than its meeting (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage
// 5): mini heart 20 cut 7 moves deep meets after 14 moves, the relaxed
// puzzle's fewest, and its path has the board's 15. The note says the moves
// at the meeting are a lower bound of the board's fewest, and the solution
// at most one more; never that 14 are the relaxed puzzle's fewest moves.
TEST_CASE("sliding session: a solve carried on as the relaxed puzzle's says what its moves are",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_carried_note");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = miniHeartBoard(20, 4);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 6;
  o.sliding.workDir = dir.string();
  SolveOptions fromSaved = o;
  fromSaved.sliding.efficiency = true;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 7;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
  const std::string paused = savedFolders(g.puz, pr, dir.string()).front();
  const std::uint64_t pausedBytes = savedFullIn(paused).freeable();
  (void)s.takeLog();
  REQUIRE(s.setOptions(fromSaved).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  const std::string note = s.note();
  INFO(note);
  REQUIRE(s.state() == SolveState::Finished);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  CHECK(pr.getSavedSolution(0).getDisassembly()->getMoves() == 15);
  checkGridPath(g, *pr.getSavedSolution(0).getDisassembly());
  const SlideRelaxedPaths r = s.slideRelaxedPaths();
  CHECK(r.paths == 1);
  CHECK(r.relaxedMoves == 14);
  CHECK(r.addedMoves == 1);
  CHECK(r.carriedFrom == 7);
  // (and, stage 6b, that the paused search was deleted on the way: at its
  // meeting's save, one end having made every level)
  CHECK(note == "The search found the solution carried on from move 7 of the paused search "
                "as the relaxed puzzle, where a small piece alone in a cell may be anywhere in it: "
                "the board's fewest moves are at least 14, and the solution, every step a move of "
                "the board, has 15, at most 1 move more than the fewest. The search that kept "
                "every level (" + sliding::bytesText(pausedBytes) + " in " + paused +
                    ") is no longer needed and was deleted.");
  // (a note of the solve's end, not of trouble: the app's noteIsTrouble)
  CHECK(note.starts_with("The search found "));
  const std::vector<LogLine> told = s.takeLog();
  CHECK(std::ranges::any_of(told, [](const LogLine& l) {
    return l.text.starts_with("A start layout slides to the goal in 15 moves (") &&
           l.text.ends_with(" of them before move 7, with every stop told apart); carried on from "
                            "move 7 as the relaxed puzzle: the board's fewest moves are at least "
                            "14, and this solution has 15, at most 1 more than the fewest).");
  }));
  CHECK(std::ranges::any_of(told, [](const LogLine& l) {
    return l.text.find("The search was carried on as the relaxed puzzle's from move 7, and the "
                       "board's fewest moves are at least 14: at most 1 more than the fewest.") !=
           std::string::npos;
  }));
  CHECK_FALSE(std::ranges::any_of(told, [](const LogLine& l) {
    return l.text.find("moves in the relaxed puzzle") != std::string::npos ||
           l.text.find("The relaxed puzzle's goal is") != std::string::npos ||
           l.text.find("the goal is 14 moves from the start there") != std::string::npos;
  }));
  CHECK(savedFolders(g.puz, pr, dir.string()).empty());
  std::filesystem::remove_all(dir);
}

// "Board 1 stays paused" (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, "The one saved
// search to carry over"): a problem paused by a version before uids has
// none, and its saved searches keep their names only while its file says
// it is paused (decision 0044). Through every way the switch ends short of
// a search that goes on to its end (no room, a disk that fails, a pause;
// then, the switch whole, a stop before any level, a disk that fails in
// the first level, a stop after it) the problem stays paused with its
// start pending and no uid, and the file saved and loaded again finds the
// search that keeps every level; after a whole switch, the carried-on one
// beside it, told as the mode's.
TEST_CASE("sliding session: a problem paused before uids stays paused through a switch cut short",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_carried_no_uid");
  const std::filesystem::path dir = scratch.path() / "work";
  // the board's file as a version before uids left it paused: no uid, and
  // the problem's state Solving
  const GridBoard g = deepCellBoard(10);
  std::string xml = test::withoutUids(io::writePuzzle(g.puz));
  const std::size_t problem = xml.find("<problem ");
  REQUIRE(problem != std::string::npos);
  const std::size_t state = xml.find("state=\"0\"", problem);
  REQUIRE(state != std::string::npos);
  REQUIRE(state < xml.find('>', problem));
  xml.replace(state, 9, "state=\"1\"");
  Result<Puzzle> loaded = io::parsePuzzle(xml);
  REQUIRE(loaded.has_value());
  Puzzle& p = *loaded;
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getUid() == 0);

  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 6;
  SolveSession s(p, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(pr.getUid() == 0);
  REQUIRE(savedFolders(p, pr, dir.string()).size() == 1);
  const std::string full = savedFolders(p, pr, dir.string()).front();
  const std::map<std::string, FileSnapshot> was = snapshot(full);

  // still paused, without a uid, and the file read again finds the search
  const auto stillPaused = [&](SlideSavedAs as, std::size_t folders) {
    CHECK(s.state() == SolveState::Paused);
    CHECK(pr.getSolveState() == ProblemState::Solving);
    CHECK(pr.getPending().size() == 1);
    CHECK(pr.getUid() == 0);
    CHECK(snapshot(full) == was);
    Result<Puzzle> again = io::parsePuzzle(io::writePuzzle(p));
    REQUIRE(again.has_value());
    const Problem& read = again->getProblem(0);
    CHECK(read.getUid() == 0);
    CHECK(read.getSolveState() == ProblemState::Solving);
    const std::vector<std::string> found = savedFolders(*again, read, dir.string());
    CHECK(found.size() == folders);
    CHECK(std::ranges::find(found, full) != found.end());
    CHECK(pendingSavedAs(*again, read, efficient.sliding) == as);
  };
  stillPaused(SlideSavedAs::Full, 1);

  {
    INFO("no room for the levels written again");
    SolveOptions tight = fromSaved;
    tight.sliding.diskBudget = 1;
    REQUIRE(s.setOptions(tight).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    const std::string note = s.note();
    INFO(note);
    CHECK(note.starts_with("The paused search could not be switched. The "
                           "saved search could not be carried on with a window of levels: its "
                           "newest levels, "));
    CHECK(note.find(" have to be written again in the relaxed puzzle's keys, which takes up to ") !=
          std::string::npos);
    CHECK(note.ends_with(" Nothing was searched. To carry it on as it was, keeping every level, "
                         "Continue it without the switch; to keep only the newest moves from the "
                         "first move, Abort, then Solve."));
    stillPaused(SlideSavedAs::Full, 1);
  }
  {
    INFO("a disk that fails as the levels are written again");
    SolveOptions failing = fromSaved;
    failing.sliding.failWriteAt = 1;
    REQUIRE(s.setOptions(failing).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    const std::string note = s.note();
    INFO(note);
    CHECK(note.starts_with("The paused search could not be switched. The "
                           "saved search could not be carried on with a window of levels: "));
    CHECK(note.find(" could not be written again in ") != std::string::npos);
    stillPaused(SlideSavedAs::Full, 1);
  }
  // the mode alone does not carry on what such a run left: the search that
  // keeps every level
  CHECK(s.resumeRefusal(efficient).find("(Efficiency mode)") != std::string::npos);
  CHECK(s.resumeRefusal(fromSaved).empty());
  CHECK(s.resumeRefusal(o).empty());
  {
    // (heard before the levels are written, among them, or once the search
    // is made: paused in each case, the saved search as it was)
    INFO("a pause as the switch begins");
    REQUIRE(s.setOptions(fromSaved).has_value());
    REQUIRE(s.resume().has_value());
    s.pause();
    s.wait();
    const bool made = savedFolders(p, pr, dir.string()).size() == 2;
    stillPaused(made ? SlideSavedAs::Efficiency : SlideSavedAs::Full, made ? 2 : 1);
  }
  std::string carried;
  const auto depthsOf = [&]() {
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    return st.side[0].depth + st.side[1].depth;
  };
  {
    INFO("the whole switch, stopped before any level");
    SolveOptions made = fromSaved;
    made.sliding.maxDepth = 6;
    REQUIRE(s.setOptions(made).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    stillPaused(SlideSavedAs::Efficiency, 2);
    const std::vector<std::string> both = savedFolders(p, pr, dir.string());
    REQUIRE(both.size() == 2);
    carried = both[0] == full ? both[1] : both[0];
    CHECK(stateMagic(carried) == "BTSLSV08");
    CHECK(depthsOf() == 6);
  }
  {
    INFO("a disk that fails as the first level is made");
    SolveOptions failing = fromSaved;
    failing.sliding.failWriteAt = 1;
    // (every set a file, so that the level's first write is the disk's)
    failing.sliding.memoryBytes = 1;
    REQUIRE(s.setOptions(failing).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    const std::string note = s.note();
    INFO(note);
    CHECK(note.find("Could not write the search's files in ") != std::string::npos);
    stillPaused(SlideSavedAs::Efficiency, 2);
    CHECK(stateMagic(carried) == "BTSLSV08");
    CHECK(depthsOf() == 6);
  }
  {
    INFO("stopped after the first level");
    SolveOptions aLevel = efficient;
    aLevel.sliding.maxDepth = 7;
    REQUIRE(s.setOptions(aLevel).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    CHECK(s.note().empty());
    stillPaused(SlideSavedAs::Efficiency, 2);
    CHECK(depthsOf() == 7);
  }
  // carried on as it was, to its end: nothing of the problem stays saved
  REQUIRE(s.setOptions(o).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(pr.getNumSolutions() == 1);
  CHECK(savedFolders(p, pr, dir.string()).empty());
  std::filesystem::remove_all(dir);
}

// "Board 1 stays paused", the guard's ending: a carried-on search whose
// guard level holds an arrangement of an end's first level refuses
// (forced here: SlideSettings::thinWall, on a board with one empty cell).
// The carried-on search is deleted; the problem, which has no uid, stays
// paused with its start pending, and its file saved and loaded again finds
// the search that keeps every level, as it was. The note says why and how
// to carry on; carried on again as it is meant, the solve goes on.
TEST_CASE("sliding session: a problem paused before uids stays paused when the guard refuses",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_carried_guard_no_uid");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = walkedCellBoard(4, 8);
  std::string xml = test::withoutUids(io::writePuzzle(g.puz));
  const std::size_t problem = xml.find("<problem ");
  REQUIRE(problem != std::string::npos);
  const std::size_t state = xml.find("state=\"0\"", problem);
  REQUIRE(state != std::string::npos);
  REQUIRE(state < xml.find('>', problem));
  xml.replace(state, 9, "state=\"1\"");
  Result<Puzzle> loaded = io::parsePuzzle(xml);
  REQUIRE(loaded.has_value());
  Puzzle& p = *loaded;
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getUid() == 0);

  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 9;
  SolveSession s(p, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(p, pr, dir.string()).size() == 1);
  const std::string full = savedFolders(p, pr, dir.string()).front();
  const std::map<std::string, FileSnapshot> was = snapshot(full);

  // the goal end's first level comes back two levels below its cut, where
  // the guard is made to stand
  SolveOptions thin = fromSaved;
  thin.sliding.thinWall = 2;
  REQUIRE(s.setOptions(thin).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  const std::string note = s.note();
  INFO(note);
  // (a level was searched and dropped; the app cannot take more levels
  // along, so the note does not name the command line's switch)
  CHECK(note.starts_with("The paused search could not be switched. The "
                         "first level it made as the relaxed puzzle at the goal end ("));
  CHECK(note.find(" moves deep there) found at least 1 arrangement in level 2 of that end of the "
                  "paused search, the oldest level taken along, which should hold none: older "
                  "levels, which were not taken along, may hold more, and those would be "
                  "searched again.") != std::string::npos);
  CHECK(note.ends_with(" That level was searched and dropped, and the search carried on is "
                       "deleted; the paused search is kept as it was unless you abort. To carry "
                       "it on as it was, Continue it without the switch; to search afresh, "
                       "Abort, then Solve again, as the relaxed puzzle from the first move or as "
                       "another search type."));
  CHECK(note.find("Nothing was searched") == std::string::npos);
  CHECK(note.find("--slide-wall-extra") == std::string::npos);
  // the log has the search's own words, with the command line's switch
  CHECK(std::ranges::any_of(s.takeLog(), [](const LogLine& l) {
    return l.text.find("carry it on again with --slide-wall-extra 2, one level more at each "
                       "end.") != std::string::npos;
  }));
  CHECK(s.state() == SolveState::Paused);
  CHECK(pr.getSolveState() == ProblemState::Solving);
  CHECK(pr.getPending().size() == 1);
  CHECK(pr.getUid() == 0);
  // the carried-on search is gone, the saved search as it was, and found
  // again by the file saved and loaded
  CHECK(savedFolders(p, pr, dir.string()) == std::vector<std::string>{full});
  CHECK(snapshot(full) == was);
  {
    Result<Puzzle> again = io::parsePuzzle(io::writePuzzle(p));
    REQUIRE(again.has_value());
    const Problem& read = again->getProblem(0);
    CHECK(read.getUid() == 0);
    CHECK(read.getSolveState() == ProblemState::Solving);
    CHECK(savedFolders(*again, read, dir.string()) == std::vector<std::string>{full});
    CHECK(pendingSavedAs(*again, read, efficient.sliding) == SlideSavedAs::Full);
  }
  // what is saved is the search that keeps every level: the mode alone
  // would begin at the first move beside it
  CHECK(s.resumeRefusal(efficient).find("(Efficiency mode)") != std::string::npos);
  CHECK(s.resumeRefusal(fromSaved).empty());

  // as it is meant: made again, and on to the path
  REQUIRE(s.setOptions(fromSaved).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  INFO(s.note());
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(pr.getNumSolutions() == 1);
  CHECK(savedFolders(p, pr, dir.string()).empty());
  std::filesystem::remove_all(dir);
}

// "Board 1 stays paused" through Free Disk and Continue (docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, stage 2; decision 0044): a problem paused before
// uids stays paused, its start pending, through a switch refused for room
// even with the cut (nothing deleted: the note says why and how to go on),
// and through a run cut short with the saved search cut (made here by the
// search of its start, stopped as the cut state was written, as a kill
// there leaves it): the file saved and loaded again finds the cut search,
// told as cut (SlideSavedAs::Cut), and Continue carries it on by the switch
// alone (resumeRefusal), to the path, the note saying what was deleted.
// Abort of a run that carries a cut search on throws it away: there is
// nothing to go back to.
TEST_CASE("sliding session: a problem paused before uids stays paused through Free Disk and "
          "Continue",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_freedisk_no_uid");
  const std::filesystem::path dir = scratch.path() / "work";
  const std::filesystem::path aside = scratch.path() / "aside";
  const GridBoard g = deepCellBoard(10);
  std::string xml = test::withoutUids(io::writePuzzle(g.puz));
  const std::size_t problem = xml.find("<problem ");
  REQUIRE(problem != std::string::npos);
  const std::size_t state = xml.find("state=\"0\"", problem);
  REQUIRE(state != std::string::npos);
  REQUIRE(state < xml.find('>', problem));
  xml.replace(state, 9, "state=\"1\"");
  Result<Puzzle> loaded = io::parsePuzzle(xml);
  REQUIRE(loaded.has_value());
  Puzzle& p = *loaded;
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getUid() == 0);

  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 6;
  SolveSession s(p, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(p, pr, dir.string()).size() == 1);
  const std::string full = savedFolders(p, pr, dir.string()).front();
  const std::map<std::string, FileSnapshot> was = snapshot(full);

  const auto stillPaused = [&](SlideSavedAs as) {
    CHECK(s.state() == SolveState::Paused);
    CHECK(pr.getSolveState() == ProblemState::Solving);
    CHECK(pr.getPending().size() == 1);
    CHECK(pr.getUid() == 0);
    Result<Puzzle> again = io::parsePuzzle(io::writePuzzle(p));
    REQUIRE(again.has_value());
    const Problem& read = again->getProblem(0);
    CHECK(read.getUid() == 0);
    CHECK(read.getSolveState() == ProblemState::Solving);
    CHECK(savedFolders(*again, read, dir.string()) == std::vector<std::string>{full});
    CHECK(pendingSavedAs(*again, read, efficient.sliding) == as);
  };
  {
    INFO("no room even with the cut");
    SolveOptions tight = fromSaved;
    tight.sliding.freeDisk = true;
    tight.sliding.pretendDiskBytes = 1;
    REQUIRE(s.setOptions(tight).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    const std::string note = s.note();
    INFO(note);
    CHECK(note.starts_with("The paused search could not be switched. The "
                           "saved search could not be carried on with a window of levels, even "
                           "with its disk freed: the switch needs about "));
    CHECK(note.ends_with(" Nothing was searched. To carry it on as it was, keeping every level, "
                         "Continue it without the switch; to keep only the newest moves from the "
                         "first move, Abort, then Solve."));
    stillPaused(SlideSavedAs::Full);
    CHECK(snapshot(full) == was);
  }

  // The search of the start, as Continue in the mode would make it, on a
  // disk the switch has room on only with the cut, stopped as the cut state
  // is written. `work` holds the problem's saved search alone.
  const auto cutIn = [&](const Puzzle& puzzle, const Problem& of, const std::filesystem::path& work,
                         const std::filesystem::path& keep) {
    FreeCase::copy(work, keep);
    FreeDiskCase f;
    f.fresh = [&]() { FreeCase::copy(keep, work); };
    f.make = [&](std::uint64_t disk) {
      SlideSearch d = efficiencySearch(3, work, true);
      d.keepSaved = false;
      d.freeDisk = true;
      d.pretendDiskBytes = disk;
      d.diskReserve = 0;
      d.meetingOnly = true;
      return d;
    };
    f.find = [&](SlideSearch& d) {
      (void)findSlidePath(puzzle, of, of.getPending().front().assembly, d);
    };
    const SwitchDisks disks = switchDisks(f, 6);
    REQUIRE(disks.cut < disks.beside);
    f.fresh();
    const StopSource cutStop;
    SlideSearch d = f.make(disks.cut);
    d.stop = cutStop.token();
    d.onCutStep = [&](SlideCutStep step) {
      if (step == SlideCutStep::Written) {
        cutStop.request(StopKind::Pause);
      }
    };
    f.find(d);
    REQUIRE(d.outcome == SlideOutcome::Stopped);
    REQUIRE_FALSE(d.cutFrom.empty());
    REQUIRE(stateMagic(d.cutFrom) == "BTSLSV10");
  };
  cutIn(p, pr, dir, aside);
  stillPaused(SlideSavedAs::Cut);
  // only the switch carries it on
  const std::string cutWords =
      "the paused search was cut to free its disk for the switch to newest moves only (Free Disk "
      "and Continue), and only that switch carries it on: set the search options as they were to "
      "carry it on; to search with these instead, Abort, then Solve";
  CHECK(s.resumeRefusal(efficient) == cutWords);
  CHECK(s.resumeRefusal(o) == cutWords);
  CHECK(s.resumeRefusal(fromSaved).empty());

  // Continue with the switch (without the option: a cut search is taken up
  // by the switch whatever it says): on to the path
  REQUIRE(s.setOptions(fromSaved).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  const std::string note = s.note();
  INFO(note);
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(pr.getNumSolutions() == 1);
  CHECK(savedFolders(p, pr, dir.string()).empty());
  CHECK(note.find("To free disk for the switch to newest moves only, ") != std::string::npos);
  CHECK(note.find(" of the paused search that the switch never reads (its visited sets and the "
                  "levels below those it takes) was deleted: there is no going back to the search "
                  "as it was.") != std::string::npos);

  {
    INFO("abort of a run that carries a cut search on");
    const std::filesystem::path other = scratch.path() / "other";
    GridBoard b = deepCellBoard(10);
    Problem& bp = b.puz.getProblem(0);
    SolveOptions inOther = stop;
    inOther.sliding.workDir = other.string();
    SolveSession a(b.puz, bp, inOther);
    REQUIRE(a.start().has_value());
    a.wait();
    REQUIRE(a.state() == SolveState::Paused);
    cutIn(b.puz, bp, other, scratch.path() / "other-aside");
    std::atomic<bool> asked{false};
    std::atomic<bool> keeps{true};
    SolveSessionTestAccess::onLog(a, [&](LogLevel, const std::string& line) {
      if (!asked.load() && line.find(kFirstLevel) != std::string::npos) {
        keeps.store(a.slideAbortKeepsPaused());
        asked.store(true);
        SolveSessionTestAccess::requestAbort(a);
      }
    });
    SolveOptions carry = fromSaved;
    carry.sliding.workDir = other.string();
    REQUIRE(a.setOptions(carry).has_value());
    REQUIRE(a.resume().has_value());
    a.wait();
    SolveSessionTestAccess::onLog(a, nullptr);
    CHECK(asked.load());
    CHECK_FALSE(keeps.load());
    a.abort();
    CHECK(a.state() == SolveState::Idle);
    CHECK(savedFolders(b.puz, bp, other.string()).empty());
    CHECK(bp.getSolveState() != ProblemState::Solving);
    CHECK(bp.getPending().empty());
  }
}

// Abort while a solve is carried on in Efficiency mode from its paused
// search that keeps every level (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage
// 6): at every moment of the run (right after Continue asked for the
// switch, while the levels are written again, in the levels of the search
// carried on, in a later run of that search) it cancels the search carried
// on and nothing more. The problem, which has no uid (paused before uids,
// decision 0044), stays paused with its start pending, the saved search's
// folder is as it was, and the file saved and loaded again finds it; the
// note says what Abort did. Abort of the solve once it is merely paused
// throws everything away, as ever.
TEST_CASE("sliding session: abort while a paused search is carried on in Efficiency mode keeps it",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_carried_abort");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = deepCellBoard(10);
  std::string xml = test::withoutUids(io::writePuzzle(g.puz));
  const std::size_t problem = xml.find("<problem ");
  REQUIRE(problem != std::string::npos);
  const std::size_t state = xml.find("state=\"0\"", problem);
  REQUIRE(state != std::string::npos);
  REQUIRE(state < xml.find('>', problem));
  xml.replace(state, 9, "state=\"1\"");
  Result<Puzzle> loaded = io::parsePuzzle(xml);
  REQUIRE(loaded.has_value());
  Puzzle& p = *loaded;
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getUid() == 0);

  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  // (stage 11) the paused search in ranked keys, as a solve saves it by
  // default (switched in one pass), and in the keys of before (the sorted
  // rewrite)
  const bool packedKeys = GENERATE(false, true);
  INFO((packedKeys ? "paused in the keys of before" : "paused in ranked keys"));
  o.sliding.packedKeys = packedKeys;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 6;
  SolveSession s(p, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(p, pr, dir.string()).size() == 1);
  const std::string full = savedFolders(p, pr, dir.string()).front();
  const std::map<std::string, FileSnapshot> was = snapshot(full);
  // (what Continue in the mode would make of it, told before)
  CHECK(pendingCarryPlan(p, pr, o.sliding).carryOn == SlideCarryOn::Relaxed);

  const std::string kept =
      "The search the switch made was aborted and deleted. The paused search it was made from is "
      "kept as it was, and the solve stays paused: Continue carries it on, and Abort now throws "
      "it away.";
  // only the search carried on is gone: the problem paused, with its start
  // pending and no uid, the saved search as it was, and the file read again
  // finds it alone
  const auto keptPaused = [&]() {
    CHECK(s.state() == SolveState::Paused);
    CHECK(s.note() == kept);
    CHECK(pr.getSolveState() == ProblemState::Solving);
    CHECK(pr.getPending().size() == 1);
    CHECK(pr.getUid() == 0);
    CHECK(savedFolders(p, pr, dir.string()) == std::vector<std::string>{full});
    CHECK(snapshot(full) == was);
    CHECK_FALSE(s.progress().slideCarriedFrom[0] + s.progress().slideCarriedFrom[1] != 0);
    Result<Puzzle> again = io::parsePuzzle(io::writePuzzle(p));
    REQUIRE(again.has_value());
    const Problem& read = again->getProblem(0);
    CHECK(read.getUid() == 0);
    CHECK(read.getSolveState() == ProblemState::Solving);
    CHECK(savedFolders(*again, read, dir.string()) == std::vector<std::string>{full});
    CHECK(pendingSavedAs(*again, read, efficient.sliding) == SlideSavedAs::Full);
    CHECK(pendingCarryPlan(*again, read, o.sliding).carryOn == SlideCarryOn::Relaxed);
  };
  // an abort asked of the run as the session logs a line that `starts`
  // (on the search's thread), then abort() once the run has ended; what
  // the session said an abort would do just before it was asked (audit D:
  // solve.status's abortKeepsPaused)
  const auto abortAt = [&](const SolveOptions& options, const std::string& starts) {
    std::atomic<bool> asked{false};
    std::atomic<bool> keeps{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (line.find(starts) != std::string::npos) {
        if (!asked.load()) {
          keeps.store(s.slideAbortKeepsPaused());
        }
        asked.store(true);
        SolveSessionTestAccess::requestAbort(s);
      }
    });
    REQUIRE(s.setOptions(options).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    CHECK(asked.load());
    CHECK(keeps.load());
    s.abort();
    // (paused now: an abort would throw the solve away)
    CHECK_FALSE(s.slideAbortKeepsPaused());
  };

  {
    INFO("right after Continue asked for the switch");
    REQUIRE(s.setOptions(fromSaved).has_value());
    REQUIRE(s.resume().has_value());
    s.abort();
    keptPaused();
  }
  {
    INFO("while the levels are written again");
    abortAt(fromSaved, " of the saved search (");
    keptPaused();
    CHECK(std::ranges::any_of(s.takeLog(), [](const LogLine& l) {
      return l.text.starts_with("The search was aborted while the levels of the saved search in ");
    }));
  }
  {
    INFO("in the first levels of the search carried on, in the run that made it");
    abortAt(fromSaved, " end made after it was carried on from ");
    keptPaused();
  }
  {
    INFO("in a later run of the search carried on");
    SolveOptions made = fromSaved;
    made.sliding.maxDepth = 6;
    REQUIRE(s.setOptions(made).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(savedFolders(p, pr, dir.string()).size() == 2);
    // the mode alone, as a later Continue may ask
    abortAt(efficient, " end made after it was carried on from ");
    keptPaused();
  }
  {
    INFO("the solve merely paused, the search carried on beside the saved one");
    SolveOptions made = fromSaved;
    made.sliding.maxDepth = 6;
    REQUIRE(s.setOptions(made).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(savedFolders(p, pr, dir.string()).size() == 2);
    s.abort();
    CHECK(s.state() == SolveState::Idle);
    CHECK(savedFolders(p, pr, dir.string()).empty());
    CHECK_FALSE(std::filesystem::exists(full));
    CHECK(pr.getSolveState() != ProblemState::Solving);
    CHECK(pr.getPending().empty());
  }
  std::filesystem::remove_all(dir);
}

// Abort keeps only the saved search the run's search is carried on from
// (sliding::carrySource; audit B), not any saved search of the problem that
// names no window and no meeting: an abort of any other run in Efficiency
// mode after a pause throws the solve away as ever. A search begun in the
// mode from the first move, met and paused in its first half (its meeting
// and the half's own search saved, the half's with no window), then
// carried on and aborted in that half; and a problem with two starts, the
// first carried on from its saved full search to its path (that search
// still saved), the second then searched from the first move in the mode
// and aborted.
TEST_CASE("sliding session: abort keeps only the saved search the run carries on from",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_carried_abort_only");
  const std::filesystem::path dir = scratch.path() / "work";
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  // (the first start's saved search kept through its path, for the second
  // start's abort to find it there: SlideSettings::keepSaved)
  fromSaved.sliding.keepSaved = true;
  const std::string kept = "The paused search it was carried on from is kept as it was";
  // a run asked to abort (or pause) as the session logs a line holding `at`
  const auto runTo = [](SolveSession& s, const std::string& at, bool abort) {
    std::atomic<bool> asked{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (!asked.load() && line.find(at) != std::string::npos) {
        asked.store(true);
        if (abort) {
          SolveSessionTestAccess::requestAbort(s);
        } else {
          s.pause();
        }
      }
    });
    REQUIRE(s.resume().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    CHECK(asked.load());
  };
  const auto thrownAway = [&](SolveSession& s, const Puzzle& p, const Problem& pr) {
    CHECK(s.state() == SolveState::Idle);
    CHECK(s.note().find(kept) == std::string::npos);
    CHECK(savedFolders(p, pr, dir.string()).empty());
    CHECK(pr.getSolveState() != ProblemState::Solving);
    CHECK(pr.getPending().empty());
  };
  {
    INFO("begun in the mode, aborted in the first half of its path");
    GridBoard g = deepCellBoard(10);
    Problem& pr = g.puz.getProblem(0);
    SolveSession s(g.puz, pr, efficient);
    std::atomic<bool> asked{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (!asked.load() && line.find("The path is made of two halves") != std::string::npos) {
        asked.store(true);
        s.pause();
      }
    });
    REQUIRE(s.start().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    REQUIRE(asked.load());
    REQUIRE(s.state() == SolveState::Paused);
    const std::vector<std::string> saved = savedFolders(g.puz, pr, dir.string());
    REQUIRE(saved.size() == 2);
    // the meeting, and the half's search: no window, no meeting
    std::size_t met = 0;
    for (const std::string& f : saved) {
      sliding::detail::SavedSearch st;
      REQUIRE(sliding::detail::readState(f, st, true));
      met += st.met ? 1 : 0;
      CHECK((st.met || st.window == 0));
    }
    CHECK(met == 1);
    REQUIRE(pr.getPending().size() == 1);
    CHECK(carrySource(g.puz, pr, pr.getPending().front().assembly, efficient.sliding).full.empty());
    runTo(s, "The path is made of two halves", true);
    s.abort();
    thrownAway(s, g.puz, pr);
    std::filesystem::remove_all(dir);
  }
  {
    INFO("two starts, the second searched from the first move in the mode");
    GridBoard g = deepCellBoard(10);
    Problem& pr = g.puz.getProblem(0);
    // the second start: a move into the first's path
    SlideSearch memory = nestedSearch(3);
    const std::optional<Separation> path = findSlidePath(g.puz, pr, *g.start, memory);
    REQUIRE(path.has_value());
    REQUIRE(path->getMoves() >= 3);
    const State& one = path->getState(1);
    Assembly second(g.puz.getGridType());
    for (unsigned int i = 0; i < g.places.size(); i++) {
      second.addPlacement(0, one.getX(i), one.getY(i), 0);
    }
    SolveOptions stop = o;
    stop.sliding.maxDepth = 6;
    SolveSession s(g.puz, pr, stop);
    REQUIRE(s.start().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
    const std::string full = savedFolders(g.puz, pr, dir.string()).front();
    REQUIRE(pr.getPending().size() == 1);
    pr.addPending(PendingAssembly{second, false, 0, 0});
    CHECK(carrySource(g.puz, pr, pr.getPending().front().assembly, fromSaved.sliding).full == full);
    CHECK(carrySource(g.puz, pr, second, fromSaved.sliding).full.empty());
    // the first start carried on to its path, the second then refused (no
    // saved search of it to carry on): paused, the full search kept
    REQUIRE(s.setOptions(fromSaved).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(pr.getPending().size() == 1);
    CHECK(pr.getPending().front().assembly == second);
    CHECK(pr.getNumSolutions() == 1);
    REQUIRE(savedFolders(g.puz, pr, dir.string()) == std::vector<std::string>{full});
    CHECK(carrySource(g.puz, pr, second, efficient.sliding).full.empty());
    // the second searched in the mode from the first move, and aborted
    REQUIRE(s.setOptions(efficient).has_value());
    runTo(s, "The path is made of two halves", true);
    s.abort();
    thrownAway(s, g.puz, pr);
    CHECK_FALSE(std::filesystem::exists(full));
    std::filesystem::remove_all(dir);
  }
}

// A search with the mode's window and keys made from a saved search before
// such a search was carried on as the relaxed puzzle's (a ranked window of
// the board's own puzzle, named without the relaxed puzzle) is told as
// that (SlideSavedAs::Window) and carried on as it is, with the mode and
// windowFromSaved: to the board's fewest moves, no search of the relaxed
// puzzle made beside it. The mode alone is refused, as it was.
TEST_CASE("sliding session: a search carried on before the relaxed switch is carried on as it is",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_carried_earlier");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = deepCellBoard(10);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  {
    const std::unique_ptr<SolveSession> all = std::make_unique<SolveSession>(g.puz, pr, o);
    REQUIRE(all->start().has_value());
    all->wait();
    REQUIRE(all->state() == SolveState::Finished);
  }
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const unsigned int fewest = pr.getSavedSolution(0).getDisassembly()->getMoves();
  pr.removeAllSolutions();

  SolveOptions stop = o;
  stop.sliding.maxDepth = 4;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
  const std::string full = savedFolders(g.puz, pr, dir.string()).front();
  REQUIRE(pr.getPending().size() == 1);

  // the switch as it was: the mode's window and ranked keys, not the
  // relaxed puzzle
  SlideSearch before = slideSearchFor(fromSaved.sliding, 3);
  before.relaxed = false;
  // (as the builds before made it: no saved search to delete in its state)
  before.keepSaved = true;
  before.threads = 2;
  before.maxDepth = 6;
  CHECK_FALSE(findSlidePath(g.puz, pr, pr.getPending().front().assembly, before).has_value());
  REQUIRE(before.outcome == SlideOutcome::Stopped);
  REQUIRE(before.convertedFrom == full);
  REQUIRE(before.rankedKeys);
  REQUIRE_FALSE(before.relaxedSearch);
  const std::vector<std::string> both = savedFolders(g.puz, pr, dir.string());
  REQUIRE(both.size() == 2);
  const std::string window = both[0] == full ? both[1] : both[0];
  CHECK(stateMagic(window) == "BTSLSV03");
  CHECK(pendingSavedAs(g.puz, pr, efficient.sliding) == SlideSavedAs::Window);
  CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::Window);
  CHECK(s.resumeRefusal(fromSaved).empty());
  CHECK(s.resumeRefusal(efficient).find("(Efficiency mode)") != std::string::npos);

  // carried on as it is, and stopped again
  SolveOptions further = fromSaved;
  further.sliding.maxDepth = 8;
  REQUIRE(s.setOptions(further).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  const std::vector<LogLine> log = s.takeLog();
  CHECK(std::ranges::any_of(log, [](const LogLine& l) {
    return l.text.find("not as the relaxed puzzle's: it is carried on as it is") !=
           std::string::npos;
  }));
  CHECK_FALSE(std::ranges::any_of(log, [](const LogLine& l) {
    return l.text.find("carried on as the relaxed puzzle's search") != std::string::npos;
  }));
  CHECK(s.note().empty());
  CHECK(savedFolders(g.puz, pr, dir.string()) == both);
  CHECK(stateMagic(window) == "BTSLSV03");
  CHECK(pendingSavedAs(g.puz, pr, efficient.sliding) == SlideSavedAs::Window);
  // the mode alone would begin at the first move beside it: refused
  CHECK(s.resumeRefusal(efficient).find("(Efficiency mode)") != std::string::npos);
  CHECK(s.resumeRefusal(fromSaved).empty());
  CHECK(s.resumeRefusal(o).empty());

  REQUIRE(s.setOptions(fromSaved).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  CHECK(pr.getSavedSolution(0).getDisassembly()->getMoves() == fewest);
  CHECK(s.note().empty());
  CHECK(s.slideRelaxedPaths().paths == 0);
  CHECK(savedFolders(g.puz, pr, dir.string()).empty());
  std::filesystem::remove_all(dir);
}

// The saved search deleted once it is no longer needed, through the session
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b), on a problem without a uid
// (paused before uids, decision 0044: its searches are found only while it
// stays paused). Carried on in Efficiency mode, the search made deletes the
// paused search once each of its ends has made its first level: the run's
// note and the progress say so, with the folder and the bytes; the problem
// stays paused with its start pending and no uid, the file saved and loaded
// again finds the search made alone, and Continue with the mode off is
// refused from then on (the search it would carry on is gone). Abort keeps
// the paused search exactly while it is there: asked for with the save that
// frees it written and the deletion not begun, it cancels the search made
// and the paused search is as it was (the deletion is not begun after a
// stop is asked for); asked for after the deletion, it throws the solve
// away as ever, and nothing is left. A pause at that same moment leaves
// both, and the next Continue deletes the paused search as it takes the
// search up. A folder that no longer holds the paused search as it was is
// kept, and the note says why.
TEST_CASE("sliding session: a solve carried on in Efficiency mode deletes the paused search once "
          "it no longer needs it",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_freed_session");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = deepCellBoard(10);
  SlideSearch memory = nestedSearch(3);
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, memory);
  REQUIRE(whole.has_value());
  const unsigned int fewest = whole->getMoves();
  std::string xml = test::withoutUids(io::writePuzzle(g.puz));
  const std::size_t problem = xml.find("<problem ");
  REQUIRE(problem != std::string::npos);
  const std::size_t state = xml.find("state=\"0\"", problem);
  REQUIRE(state != std::string::npos);
  REQUIRE(state < xml.find('>', problem));
  xml.replace(state, 9, "state=\"1\"");
  Result<Puzzle> loaded = io::parsePuzzle(xml);
  REQUIRE(loaded.has_value());
  Puzzle& p = *loaded;
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getUid() == 0);

  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  // (stage 11) the paused search in ranked keys, as a solve saves it by
  // default (switched in one pass), and in the keys of before (the sorted
  // rewrite)
  const bool packedKeys = GENERATE(false, true);
  INFO((packedKeys ? "paused in the keys of before" : "paused in ranked keys"));
  o.sliding.packedKeys = packedKeys;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 6;
  SolveSession s(p, pr, stop);
  const std::string keptNote =
      "The search the switch made was aborted and deleted. The paused search it was made from is "
      "kept as it was, and the solve stays paused: Continue carries it on, and Abort now throws "
      "it away.";

  // The solve begun afresh and paused with every level kept, 3 + 3 moves
  // deep: the paused search's folder.
  const auto pausedFull = [&]() {
    REQUIRE(s.setOptions(stop).has_value());
    REQUIRE(s.start().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    const std::vector<std::string> saved = savedFolders(p, pr, dir.string());
    REQUIRE(saved.size() == 1);
    REQUIRE(pr.getUid() == 0);
    return saved.front();
  };
  // A run of `options` (Continue) with a stop asked for as the session logs
  // the first line that holds `at`: an abort (abort() once the run ended)
  // or a pause.
  // What the session said an abort would do as the line was logged
  // (audit D: solve.status's abortKeepsPaused) is returned.
  const auto runTo = [&](const SolveOptions& options, const std::string& at, bool abort) {
    std::atomic<bool> asked{false};
    std::atomic<bool> keeps{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (!asked.load() && line.find(at) != std::string::npos) {
        asked.store(true);
        keeps.store(s.slideAbortKeepsPaused());
        if (abort) {
          SolveSessionTestAccess::requestAbort(s);
        } else {
          s.pause();
        }
      }
    });
    REQUIRE(s.setOptions(options).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    CHECK(asked.load());
    if (abort) {
      s.abort();
    }
    return keeps.load();
  };
  // the problem as the file saved and read again has it
  const auto reread = [&]() {
    Result<Puzzle> again = io::parsePuzzle(io::writePuzzle(p));
    REQUIRE(again.has_value());
    return std::move(*again);
  };
  const auto thrownAway = [&]() {
    CHECK(s.state() == SolveState::Idle);
    CHECK(savedFolders(p, pr, dir.string()).empty());
    CHECK(std::filesystem::is_empty(dir));
    CHECK(pr.getSolveState() != ProblemState::Solving);
    CHECK(pr.getPending().empty());
    CHECK(s.progress().slideFreedFolder.empty());
  };

  {
    INFO("abort with the save that frees it written, the deletion not begun");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    CHECK(runTo(fromSaved, kNoLongerNeeds, true));
    CHECK(s.state() == SolveState::Paused);
    CHECK(s.note() == keptNote);
    CHECK(pr.getSolveState() == ProblemState::Solving);
    CHECK(pr.getPending().size() == 1);
    CHECK(pr.getUid() == 0);
    CHECK(savedFolders(p, pr, dir.string()) == std::vector<std::string>{full});
    CHECK(was.now() == FullNow::Whole);
    CHECK(s.progress().slideFreedFolder.empty());
    const std::vector<LogLine> log = s.takeLog();
    CHECK(std::ranges::any_of(log, [&](const LogLine& l) {
      return l.text == "A stop was asked for: the saved search in " + full +
                           " is left as it is for now.";
    }));
    CHECK_FALSE(std::ranges::any_of(
        log, [](const LogLine& l) { return l.text.find(kIsDeleted) != std::string::npos; }));
    const Puzzle again = reread();
    const Problem& read = again.getProblem(0);
    CHECK(read.getUid() == 0);
    CHECK(savedFolders(again, read, dir.string()) == std::vector<std::string>{full});
    CHECK(pendingCarryPlan(again, read, o.sliding).carryOn == SlideCarryOn::Relaxed);
  }
  {
    INFO("abort after the deletion");
    const std::string full = pausedFull();
    CHECK_FALSE(runTo(fromSaved, kIsDeleted, true));
    CHECK_FALSE(std::filesystem::exists(full));
    CHECK(s.note().find("is kept as it was") == std::string::npos);
    thrownAway();
  }
  {
    INFO("carried on past both ends' first levels in one run, then aborted while paused");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    const std::uint64_t bytes = was.freeable();
    SolveOptions made = fromSaved;
    made.sliding.maxDepth = 8;
    REQUIRE(s.setOptions(made).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    CHECK(s.note() == "The search that kept every level (" + sliding::bytesText(bytes) + " in " +
                          full + ") is no longer needed and was deleted.");
    CHECK(s.progress().slideFreedFolder == full);
    CHECK(s.progress().slideFreedBytes == bytes);
    CHECK(was.now() == FullNow::Gone);
    CHECK(savedFolders(p, pr, dir.string()).size() == 1);
    // (the run that made the search left the paused one to be carried on
    // as it was, while it was there: no more)
    CHECK(s.resumeRefusal(o).find("(Efficiency mode)") != std::string::npos);
    CHECK(s.resumeRefusal(efficient).empty());
    s.abort();
    thrownAway();
  }
  {
    INFO("paused with the save that frees it written, then carried on");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    const std::uint64_t bytes = was.freeable();
    runTo(fromSaved, kNoLongerNeeds, false);
    REQUIRE(s.state() == SolveState::Paused);
    // both saved, the paused search as it was; nothing told yet
    const std::vector<std::string> both = savedFolders(p, pr, dir.string());
    REQUIRE(both.size() == 2);
    const std::string carried = both[0] == full ? both[1] : both[0];
    CHECK(was.now() == FullNow::Whole);
    CHECK(s.note().empty());
    CHECK(s.progress().slideFreedFolder.empty());
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    CHECK(st.source.toFree);
    CHECK(noLongerNeeds(st));
    // (while it is there it may still be carried on as it was)
    CHECK(s.resumeRefusal(o).empty());
    (void)s.takeLog();

    // Continue, with the mode alone: deleted as the search is taken up
    SolveOptions on = efficient;
    on.sliding.maxDepth = st.side[0].depth + st.side[1].depth;
    REQUIRE(s.setOptions(on).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    const std::string note = "The search that kept every level (" + sliding::bytesText(bytes) +
                             " in " + full + ") is no longer needed and was deleted.";
    CHECK(s.note() == note);
    CHECK(s.progress().slideFreedFolder == full);
    CHECK(s.progress().slideFreedBytes == bytes);
    CHECK(was.now() == FullNow::Gone);
    CHECK(savedFolders(p, pr, dir.string()) == std::vector<std::string>{carried});
    const std::vector<LogLine> log = s.takeLog();
    CHECK(std::ranges::any_of(log, [&](const LogLine& l) {
      return l.level == LogLevel::Info &&
             l.text.starts_with("The saved search in " + full + kIsDeleted);
    }));
    // still paused, its start pending, no uid; the file read again finds
    // the search made, the mode's own
    CHECK(pr.getSolveState() == ProblemState::Solving);
    CHECK(pr.getPending().size() == 1);
    CHECK(pr.getUid() == 0);
    {
      const Puzzle again = reread();
      const Problem& read = again.getProblem(0);
      CHECK(read.getUid() == 0);
      CHECK(read.getSolveState() == ProblemState::Solving);
      CHECK(savedFolders(again, read, dir.string()) == std::vector<std::string>{carried});
      CHECK(pendingSavedAs(again, read, efficient.sliding) == SlideSavedAs::Efficiency);
      CHECK(pendingCarryPlan(again, read, o.sliding).carryOn == SlideCarryOn::None);
    }
    // Continue with the mode off would begin at the first move beside the
    // search made: refused, now that the paused search is gone
    CHECK(s.resumeRefusal(o).find("(Efficiency mode)") != std::string::npos);
    CHECK(s.resumeRefusal(efficient).empty());
    CHECK(s.resumeRefusal(fromSaved).empty());

    {
      // (audit D) the engine started again: a session of the file read
      // again, which knows nothing of the deletion and is told again where
      // the search made was carried on from; an abort while it runs throws
      // the solve away, and the session says so
      Puzzle again = reread();
      Problem& read = again.getProblem(0);
      SolveSession later(again, read, efficient);
      std::atomic<bool> asked{false};
      std::atomic<bool> carriedTold{false};
      std::atomic<bool> keeps{true};
      SolveSessionTestAccess::onLog(later, [&](LogLevel, const std::string& line) {
        if (!asked.load() && line.starts_with("Carried on the saved search in ")) {
          asked.store(true);
          const SolveProgress now = later.progress();
          carriedTold.store(now.slideCarriedFrom[0] + now.slideCarriedFrom[1] != 0);
          keeps.store(later.slideAbortKeepsPaused());
          later.pause();
        }
      });
      REQUIRE(later.resume().has_value());
      later.wait();
      SolveSessionTestAccess::onLog(later, nullptr);
      CHECK(asked.load());
      CHECK(carriedTold.load());
      CHECK(later.progress().slideFreedFolder.empty());
      CHECK_FALSE(keeps.load());
      REQUIRE(later.state() == SolveState::Paused);
      CHECK(savedFolders(again, read, dir.string()) == std::vector<std::string>{carried});
    }

    // on to the solution: nothing more said of it in the note, and the
    // progress still tells what was deleted
    REQUIRE(s.setOptions(efficient).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Finished);
    REQUIRE(pr.getNumberOfSavedSolutions() == 1);
    CHECK(pr.getSavedSolution(0).getDisassembly()->getMoves() == fewest);
    CHECK(s.note().empty());
    CHECK(s.progress().slideFreedFolder == full);
    CHECK(savedFolders(p, pr, dir.string()).empty());
    CHECK(std::filesystem::is_empty(dir));
    pr.removeAllSolutions();
  }
#ifndef _WIN32
  {
    INFO("a file of the paused search that cannot be deleted: not told as deleted until it is");
    const std::string full = pausedFull();
    const std::uint64_t bytes = savedFullIn(full).freeable();
    runTo(fromSaved, kNoLongerNeeds, false);
    REQUIRE(s.state() == SolveState::Paused);
    const std::vector<std::string> both = savedFolders(p, pr, dir.string());
    REQUIRE(both.size() == 2);
    const std::string carried = both[0] == full ? both[1] : both[0];
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    const std::uint64_t stateBytes =
        std::filesystem::file_size(std::filesystem::path(full) / "state.bin");
    const std::filesystem::path stuck = std::filesystem::path(full) / "stuck";
    std::filesystem::create_directories(stuck);
    std::ofstream(stuck / "file", std::ios::binary) << "held";
    std::filesystem::permissions(stuck, std::filesystem::perms::owner_read |
                                            std::filesystem::perms::owner_exec);
    struct Writable {
      std::filesystem::path dir;
      ~Writable() {
        std::error_code ec;
        std::filesystem::permissions(dir, std::filesystem::perms::owner_all, ec);
      }
    };
    const Writable again{stuck};
    if (std::ofstream(stuck / "probe").good()) {
      // (a user the permissions do not hold: nothing to try)
      WARN("a folder without write permission could be written to: not tried");
    } else {
      SolveOptions on = efficient;
      on.sliding.maxDepth = st.side[0].depth + st.side[1].depth;
      REQUIRE(s.setOptions(on).has_value());
      REQUIRE(s.resume().has_value());
      s.wait();
      REQUIRE(s.state() == SolveState::Paused);
      CHECK(s.note() ==
            "The search that kept every level is no longer needed and is being deleted, but 1 "
            "file of it could not be deleted (" + sliding::bytesText(bytes - stateBytes) + " of " +
                full + " freed so far). What is left is deleted when the search is next carried "
                "on.");
      // not freed yet: the progress tells none
      CHECK(s.progress().slideFreedFolder.empty());
      CHECK(s.progress().slideFreedBytes == 0);
      CHECK(savedFolders(p, pr, dir.string()) == std::vector<std::string>{carried});
      // deletable now: deleted as the search is next taken up, and told
      // with all the paused search took
      std::filesystem::permissions(stuck, std::filesystem::perms::owner_all);
      REQUIRE(s.resume().has_value());
      s.wait();
      REQUIRE(s.state() == SolveState::Paused);
      CHECK(s.note() == "The search that kept every level (" + sliding::bytesText(bytes) + " in " +
                            full + ") is no longer needed and was deleted.");
      CHECK(s.progress().slideFreedFolder == full);
      CHECK(s.progress().slideFreedBytes == bytes);
      CHECK_FALSE(std::filesystem::exists(full));
    }
    s.abort();
    thrownAway();
  }
#endif
  {
    INFO("the folder no longer the paused search as it was: kept, and the note says why");
    const std::string full = pausedFull();
    runTo(fromSaved, kNoLongerNeeds, false);
    REQUIRE(s.state() == SolveState::Paused);
    const std::vector<std::string> both = savedFolders(p, pr, dir.string());
    REQUIRE(both.size() == 2);
    const std::string carried = both[0] == full ? both[1] : both[0];
    // (carried on since, by another program say: more visited)
    sliding::detail::SavedSearch changed;
    REQUIRE(sliding::detail::readState(full, changed, true));
    changed.visited += 5;
    REQUIRE(sliding::detail::writeState(full, changed));
    const SavedFull was = savedFullIn(full);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(carried, st, true));
    SolveOptions on = efficient;
    on.sliding.maxDepth = st.side[0].depth + st.side[1].depth;
    REQUIRE(s.setOptions(on).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    INFO(s.note());
    CHECK(s.note().starts_with("The search that kept every level is no longer needed, but its "
                               "folder " + full + " was not deleted: the search in it is not as "
                               "it was when the search was made from it"));
    CHECK(s.note().ends_with("): it was carried on since. It is kept as it is."));
    CHECK(s.progress().slideFreedFolder.empty());
    CHECK(was.now() == FullNow::Whole);
    CHECK(savedFolders(p, pr, dir.string()) == both);
    // merely paused: Abort throws everything away, as ever
    s.abort();
    thrownAway();
  }
  std::filesystem::remove_all(dir);
}

// A solve carried on in Efficiency mode whose search meets before each of
// its ends has made a level, through the session (audit B): the paused
// search is kept through the halves of the path and deleted once the path
// is joined, so the solve's last note tells it. The deep cell board paused
// 4 + 4 moves deep, a problem without a uid.
//  - In one run: the solution, the note and the progress telling what was
//    deleted.
//  - Abort while the halves are made: the search made is thrown away, the
//    paused search is as it was, and the solve stays paused with it.
//  - Paused in the halves, and the meeting's state then made to say more
//    moves than the path has (a path that breaks the search's bound; no
//    search found makes one): Continue is refused, the note says that the
//    meeting and the paused search are both kept, and so they are; Continue
//    with the mode off carries the paused search on to the solution.
//  - The same with the paused search deleted meanwhile: nothing is left to
//    go back to, so the solution found is given, and the note says that
//    nothing is known of how near the fewest moves it is.
TEST_CASE("sliding session: a solve carried on in Efficiency mode whose ends meet keeps the paused "
          "search until its path is joined",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_freed_met_session");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = deepCellBoard(10);
  SlideSearch memory = nestedSearch(3);
  const std::optional<Separation> whole = findSlidePath(g.puz, g.pr(), *g.start, memory);
  REQUIRE(whole.has_value());
  const unsigned int fewest = whole->getMoves();
  std::string xml = test::withoutUids(io::writePuzzle(g.puz));
  const std::size_t problem = xml.find("<problem ");
  REQUIRE(problem != std::string::npos);
  const std::size_t state = xml.find("state=\"0\"", problem);
  REQUIRE(state != std::string::npos);
  REQUIRE(state < xml.find('>', problem));
  xml.replace(state, 9, "state=\"1\"");
  Result<Puzzle> loaded = io::parsePuzzle(xml);
  REQUIRE(loaded.has_value());
  Puzzle& p = *loaded;
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getUid() == 0);

  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  // (stage 11) the paused search in ranked keys, as a solve saves it by
  // default (switched in one pass), and in the keys of before (the sorted
  // rewrite)
  const bool packedKeys = GENERATE(false, true);
  INFO((packedKeys ? "paused in the keys of before" : "paused in ranked keys"));
  o.sliding.packedKeys = packedKeys;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions fromSaved = efficient;
  fromSaved.sliding.windowFromSaved = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 8;
  SolveSession s(p, pr, stop);
  // The solve begun afresh and paused with every level kept, 4 + 4 moves
  // deep: the paused search's folder.
  const auto pausedFull = [&]() {
    pr.removeAllSolutions();
    REQUIRE(s.setOptions(stop).has_value());
    REQUIRE(s.start().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    const std::vector<std::string> saved = savedFolders(p, pr, dir.string());
    REQUIRE(saved.size() == 1);
    return saved.front();
  };
  // Continue with `options`, a stop asked for as the session logs the first
  // line that holds `at`: an abort (abort() once the run ended) or a pause.
  const auto runTo = [&](const SolveOptions& options, const std::string& at, bool abort) {
    std::atomic<bool> asked{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (!asked.load() && line.find(at) != std::string::npos) {
        asked.store(true);
        if (abort) {
          SolveSessionTestAccess::requestAbort(s);
        } else {
          s.pause();
        }
      }
    });
    REQUIRE(s.setOptions(options).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    CHECK(asked.load());
    if (abort) {
      s.abort();
    }
  };
  // The folder of the search made (its meeting), among the saved ones.
  const auto meetingIn = [&](const std::string& full) {
    std::string meeting;
    for (const std::string& folder : savedFolders(p, pr, dir.string())) {
      sliding::detail::SavedSearch st;
      if (folder != full && sliding::detail::readState(folder, st, true) && st.met) {
        meeting = folder;
      }
    }
    REQUIRE_FALSE(meeting.empty());
    return meeting;
  };
  // paused in the halves, the meeting's state then saying 10 moves more
  const auto pausedBroken = [&](const std::string& full, const SavedFull& was) {
    runTo(fromSaved, kTwoHalves, false);
    REQUIRE(s.state() == SolveState::Paused);
    CHECK(was.now() == FullNow::Whole);
    CHECK(s.note().empty());
    CHECK(s.progress().slideFreedFolder.empty());
    const std::string meeting = meetingIn(full);
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(meeting, st, true));
    CHECK(st.source.toFree);
    CHECK(st.source.searchKey == folderKey(full));
    st.side[0].depth += 10;
    REQUIRE(sliding::detail::writeState(meeting, st));
    return meeting;
  };

  {
    INFO("in one run: deleted once the path is joined");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    const std::uint64_t bytes = was.freeable();
    // (the paused search whole as the halves begin)
    std::atomic<bool> wholeAtHalves{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (line.starts_with(kTwoHalves)) {
        wholeAtHalves.store(was.now() == FullNow::Whole);
      }
    });
    REQUIRE(s.setOptions(fromSaved).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    REQUIRE(s.state() == SolveState::Finished);
    CHECK(wholeAtHalves.load());
    REQUIRE(pr.getNumberOfSavedSolutions() == 1);
    CHECK(pr.getSavedSolution(0).getDisassembly()->getMoves() == fewest);
    CHECK(s.note() == "The search that kept every level (" + sliding::bytesText(bytes) + " in " +
                          full + ") is no longer needed and was deleted.");
    CHECK(s.progress().slideFreedFolder == full);
    CHECK(s.progress().slideFreedBytes == bytes);
    CHECK(was.now() == FullNow::Gone);
    CHECK(std::filesystem::is_empty(dir));
  }
  {
    INFO("abort while the halves are made: the paused search kept, the solve paused with it");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    runTo(fromSaved, kTwoHalves, true);
    CHECK(s.state() == SolveState::Paused);
    CHECK(s.note() ==
          "The search the switch made was aborted and deleted. The paused search it was made "
          "from is kept as it was, and the solve stays paused: Continue carries it on, and Abort "
          "now throws it away.");
    CHECK(pr.getPending().size() == 1);
    CHECK(savedFolders(p, pr, dir.string()) == std::vector<std::string>{full});
    CHECK(was.now() == FullNow::Whole);
    CHECK(s.progress().slideFreedFolder.empty());
    CHECK(pendingCarryPlan(p, pr, o.sliding).carryOn == SlideCarryOn::Relaxed);
    s.abort();
    CHECK(std::filesystem::is_empty(dir));
  }
  {
    INFO("a path that breaks the bound: refused, the paused search there to go back to");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    const std::string meeting = pausedBroken(full, was);
    for (int again = 0; again < 2; again++) {
      REQUIRE(s.setOptions(again == 0 ? fromSaved : efficient).has_value());
      REQUIRE(s.resume().has_value());
      s.wait();
      REQUIRE(s.state() == SolveState::Paused);
      const std::string note = s.note();
      INFO(note);
      CHECK(note.starts_with("1 start layout was not searched completely. The saved search in " +
                             meeting + " could not be carried on: its two ends met after 20 "
                             "moves, carried on as the relaxed puzzle's from move 8, which should "
                             "be no more than the board's fewest, and the path searched on the "
                             "board through the arrangement they met at has " +
                             std::to_string(fewest) + ". It is kept as it is, and so is the saved "
                             "search it was made from, in " + full + "."));
      CHECK(pr.getPending().size() == 1);
      CHECK(pr.getNumberOfSavedSolutions() == 0);
      CHECK(was.now() == FullNow::Whole);
      CHECK(std::filesystem::exists(meeting));
      CHECK(s.progress().slideFreedFolder.empty());
    }
    // gone back to: with the mode off the paused search is carried on as it
    // was, to the solution
    CHECK(s.resumeRefusal(o).empty());
    REQUIRE(s.setOptions(o).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Finished);
    REQUIRE(pr.getNumberOfSavedSolutions() == 1);
    CHECK(pr.getSavedSolution(0).getDisassembly()->getMoves() == fewest);
    CHECK(s.slideRelaxedPaths().paths == 0);
    CHECK(savedFolders(p, pr, dir.string()).empty());
  }
  {
    INFO("the same with the paused search gone: the solution found is given, the note says how");
    const std::string full = pausedFull();
    const SavedFull was = savedFullIn(full);
    const std::string meeting = pausedBroken(full, was);
    std::filesystem::remove_all(full);
    (void)s.takeLog();
    REQUIRE(s.setOptions(efficient).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Finished);
    REQUIRE(pr.getNumberOfSavedSolutions() == 1);
    CHECK(pr.getSavedSolution(0).getDisassembly()->getMoves() == fewest);
    const std::string moves = std::to_string(fewest) + " moves";
    CHECK(s.note() ==
          "The search found the solution carried on from move 8 of the paused search as the "
          "relaxed puzzle, and its path broke the bound that search's moves are held to (the log "
          "says how). The paused search was no longer there to go back to, so the solution found "
          "is given all the same: it has " + moves + ", and nothing is known of how near the "
          "fewest that is.");
    const SlideRelaxedPaths told = s.slideRelaxedPaths();
    CHECK(told.paths == 1);
    CHECK(told.relaxedMoves == 0);
    CHECK(told.addedMoves == fewest);
    CHECK(told.carriedFrom == 8);
    const std::vector<LogLine> log = s.takeLog();
    CHECK(std::ranges::any_of(log, [&](const LogLine& l) {
      return l.level == LogLevel::Warning &&
             l.text.starts_with("The search in " + meeting +
                                " breaks the bound its moves are held to: ");
    }));
    CHECK(std::ranges::any_of(log, [&](const LogLine& l) {
      return l.text.starts_with("A start layout slides to the goal in " + moves) &&
             l.text.ends_with("; carried on from move 8 as the relaxed puzzle; its path broke "
                              "the bound the search's moves are held to (the log says how), so "
                              "nothing is said of how near the fewest moves this solution's " +
                              std::to_string(fewest) + " are).");
    }));
    CHECK(s.progress().slideFreedFolder.empty());
    CHECK(savedFolders(p, pr, dir.string()).empty());
  }
  std::filesystem::remove_all(dir);
}

// Continue in Efficiency mode from a saved search that is not there: the
// search is refused, nothing is searched, and the note says why and what
// to do; the solve stays paused, and carried on without the mode it
// searches its start.
TEST_CASE("sliding session: Efficiency mode refused a saved search to carry on says why",
          "[sliding][session][cells][window][resume]") {
  const ScratchDir scratch("slide_efficiency_refused");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = deepCellBoard(10);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions stop = o;
  stop.sliding.maxDepth = 4;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  std::filesystem::remove_all(dir);
  CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::None);

  SolveOptions fromSaved = o;
  fromSaved.sliding.efficiency = true;
  fromSaved.sliding.windowFromSaved = true;
  REQUIRE(s.setOptions(fromSaved).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  CHECK(pr.getPending().size() == 1);
  CHECK_FALSE(s.slideSavedUnread());
  const std::string note = s.note();
  CHECK(note.starts_with("The paused search could not be switched. There "
                         "is no saved search of this start to carry on with a window of levels"));
  CHECK(note.ends_with(" Nothing was searched. To carry it on as it was, keeping every level, "
                       "Continue it without the switch; to keep only the newest moves from the "
                       "first move, Abort, then Solve."));
  CHECK(note.find("not searched completely") == std::string::npos);

  REQUIRE(s.setOptions(o).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(pr.getNumSolutions() == 1);
  CHECK(s.note().empty());
  std::filesystem::remove_all(dir);
}

// A solve begun in Efficiency mode is saved as the mode's (pendingSavedAs),
// and Continue without the mode is refused as another search, the mode told.
TEST_CASE("sliding session: a solve paused in Efficiency mode is told as the mode's",
          "[sliding][session][cells][window][resume]") {
  const ScratchDir scratch("slide_efficiency_paused");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = deepCellBoard(10);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.grid = 3;
  o.sliding.workDir = dir.string();
  SolveOptions efficient = o;
  efficient.sliding.efficiency = true;
  SolveOptions stop = efficient;
  stop.sliding.maxDepth = 4;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
  CHECK(stateMagic(savedFolders(g.puz, pr, dir.string()).front()) == "BTSLSV03");
  CHECK(pendingSavedAs(g.puz, pr, o.sliding) == SlideSavedAs::Efficiency);
  CHECK(pendingSavedAs(g.puz, pr, efficient.sliding) == SlideSavedAs::Efficiency);
  CHECK(s.resumeRefusal(efficient).empty());
  CHECK(s.resumeRefusal(o).find("(Efficiency mode)") != std::string::npos);
  REQUIRE(s.setOptions(efficient).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(pr.getNumSolutions() == 1);
  const SlideRelaxedPaths relaxed = s.slideRelaxedPaths();
  CHECK(relaxed.paths == 1);
  // a note only where the replay added moves
  CHECK(s.note().empty() == (relaxed.addedMoves == 0));
  std::filesystem::remove_all(dir);
}

// The halves of a search with a window of levels are told as they are made
// (SlideSearch::halves): which, of how many moves, how deep; nothing once
// the path is whole, and nothing of a half's halves.
TEST_CASE("sliding: the halves of a search with a window of levels are told as they are made",
          "[sliding][cells][window]") {
  const GridBoard g = deepCellBoard(10);
  SlideHalfProgress told;
  SlideSearch search = nestedSearch(3);
  search.window = 3;
  search.halves = &told;
  struct Seen {
    unsigned int half = 0;
    unsigned int moves = 0;
    std::uint64_t deepest = 0;
  };
  std::vector<Seen> seen;
  search.onHalf = [&](SlideSearch& half, bool) {
    CHECK(half.halves == nullptr);
    seen.push_back({told.half.load(), told.moves.load(), 0});
    CHECK(told.since.load() != 0);
    const std::function<void(std::uint64_t)> depth = half.onDepth;
    REQUIRE(depth);
    half.onDepth = [&, depth](std::uint64_t d) {
      depth(d);
      CHECK(told.depth.load() == d);
      seen.back().deepest = std::max(seen.back().deepest, d);
    };
  };
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, search);
  REQUIRE(path.has_value());
  REQUIRE(search.meeting.has_value());
  REQUIRE(seen.size() == 2);
  CHECK(seen[0].half == 1);
  CHECK(seen[0].moves == search.meeting->fromStart);
  CHECK(seen[1].half == 2);
  CHECK(seen[1].moves == search.meeting->fromGoal);
  for (const Seen& h : seen) {
    CHECK(h.deepest > 0);
    CHECK(h.deepest <= h.moves);
  }
  CHECK(told.half.load() == 0);
  CHECK(told.since.load() == 0);
}

// ---- The search type apart from its storage (docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, stage 6a): SlidingOptions::relaxedPuzzle and
// newestOnly, Efficiency mode read as the two, and every switch the API asks
// for through them.

namespace {

// A solve's sliding options with nested slides on a grid of `grid` (0: a
// full search), its searches in `dir`.
SlidingOptions modelOptions(int grid, const std::filesystem::path& dir) {
  SlidingOptions o;
  o.nested = true;
  o.grid = grid;
  o.workDir = dir.string();
  return o;
}

// Efficiency mode's options split into the search type and its storage.
SlidingOptions relaxedNewest(SlidingOptions o) {
  o.relaxedPuzzle = true;
  o.newestOnly = true;
  return o;
}

}  // namespace

// Efficiency mode is the relaxed puzzle and newest moves only together where
// it applies (nested slides on a grid): the same settings, so the same names,
// on a board with the relaxed puzzle and on one with no cell model (where
// the relaxed puzzle and ranked keys are asked for and not used, and name
// the search all the same); and a search saved with the mode is carried on
// by the two. Without a grid the mode plays no part, and newest moves only
// keeps a window of 4 (a full search's); the relaxed puzzle plays no part
// there, in the search or its name; newest moves only alone keeps the
// board's own puzzle in its default keys, as Free Disk and Continue's own
// switch makes it. Without nested slides neither plays a part.
TEST_CASE("sliding: Efficiency mode is the relaxed puzzle and newest moves only by name and by "
          "search",
          "[sliding][cells][window][relaxed][resume]") {
  const ScratchDir scratch("slide_model_names");
  const std::filesystem::path dir = scratch.path() / "work";
  const auto settingsAlike = [](const SlideSettings& a, const SlideSettings& b) {
    CHECK(a.window == b.window);
    CHECK(a.ranked == b.ranked);
    CHECK(a.relaxed == b.relaxed);
    CHECK(a.rankedDefault == b.rankedDefault);
  };
  const auto onGrid = [&](const GridBoard& g, bool relaxedBoard) {
    const SlidingOptions o = modelOptions(3, dir);
    SlidingOptions efficient = o;
    efficient.efficiency = true;
    const SlidingOptions split = relaxedNewest(o);
    settingsAlike(slideSettingsFor(efficient, 3), slideSettingsFor(split, 3));
    CHECK(namesDiffer(slideNaming(efficient, 3), slideNaming(split, 3)).empty());
    CHECK(windowApplies(split, 3));
    CHECK(searchName(g.puz, g.pr(), *g.start, solveSearch(efficient, dir)).folder ==
          searchName(g.puz, g.pr(), *g.start, solveSearch(split, dir)).folder);
    // newest moves only alone: the board's own puzzle, in its default keys
    SlidingOptions newest = o;
    newest.newestOnly = true;
    const SlideSettings own = slideSettingsFor(newest, 3);
    CHECK(own.window == kSlideEfficiencyWindow);
    CHECK_FALSE(own.ranked);
    CHECK_FALSE(own.relaxed);
    CHECK(own.rankedDefault);
    CHECK_FALSE(namesDiffer(slideNaming(newest, 3), slideNaming(split, 3)).empty());
    // the relaxed puzzle alone, every level kept
    SlidingOptions relaxed = o;
    relaxed.relaxedPuzzle = true;
    CHECK(slideSettingsFor(relaxed, 3).relaxed);
    CHECK(slideSettingsFor(relaxed, 3).window == 0);
    CHECK_FALSE(windowApplies(relaxed, 3));
    // saved with the mode, carried on by the two
    std::filesystem::remove_all(dir);
    SlideSearch saved = solveSearch(efficient, dir);
    saved.maxDepth = 4;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, saved).has_value());
    REQUIRE(saved.outcome == SlideOutcome::Stopped);
    REQUIRE(saved.saved);
    CHECK(saved.relaxedSearch == relaxedBoard);
    const std::set<std::string> folders = foldersIn(dir);
    REQUIRE(folders.size() == 1);
    SlideSearch carried = solveSearch(split, dir);
    carried.maxDepth = 6;
    (void)findSlidePath(g.puz, g.pr(), *g.start, carried);
    CHECK(carried.resumed);
    CHECK(carried.relaxedSearch == relaxedBoard);
    CHECK(foldersIn(dir) == folders);
    std::filesystem::remove_all(dir);
  };
  {
    INFO("a cell board with the relaxed puzzle");
    onGrid(deepCellBoard(10), true);
  }
  {
    INFO("a board with no cell model");
    onGrid(settledHeartBoard(kHeartSeeds[0]), false);
  }
  {
    INFO("a full search");
    const SlidingOptions o = modelOptions(0, dir);
    SlidingOptions efficient = o;
    efficient.efficiency = true;
    CHECK_FALSE(windowApplies(efficient, 0));
    CHECK(namesDiffer(slideNaming(efficient, 0), slideNaming(o, 0)).empty());
    SlidingOptions relaxed = o;
    relaxed.relaxedPuzzle = true;
    CHECK(namesDiffer(slideNaming(relaxed, 0), slideNaming(o, 0)).empty());
    const SlideSettings split = slideSettingsFor(relaxedNewest(o), 0);
    CHECK(split.window == kSlideFullWindow);
    CHECK_FALSE(split.relaxed);
    CHECK_FALSE(split.ranked);
    CHECK(freeDiskWindow(0) == kSlideFullWindow);
  }
  {
    INFO("without nested slides");
    SlidingOptions flat = relaxedNewest(modelOptions(3, dir));
    flat.nested = false;
    CHECK_FALSE(windowApplies(flat, 3));
    CHECK_FALSE(slideSettingsFor(flat, 3).relaxed);
    CHECK(namesDiffer(slideNaming(flat, 3), slideNaming(SlidingOptions{}, 3)).empty());
  }
  // (what a switch is made from: every level kept, with the relaxed puzzle
  // or the board's own; Efficiency mode off leaves the relaxed puzzle off)
  SlidingOptions asked = relaxedNewest(modelOptions(3, dir));
  asked.windowFromSaved = true;
  asked.relaxedFromWindow = true;
  asked.efficiency = true;
  const SlidingOptions kept = fullOptionsOf(asked, false);
  CHECK(kept.relaxedPuzzle);
  CHECK_FALSE((kept.newestOnly || kept.efficiency || kept.windowFromSaved || kept.relaxedFromWindow));
  CHECK_FALSE(fullOptionsOf(asked, true).relaxedPuzzle);
  SlidingOptions none = modelOptions(3, dir);
  CHECK(windowOptionsOf(none, 3).efficiency);
  CHECK(windowOptionsOf(asked, 3).relaxedFromWindow);
  CHECK_FALSE(windowOptionsOf(relaxedNewest(none), 3).efficiency);
}

// sliding.resumeAdvice's found (foundSaved): where the options name none
// of a paused solve's saved search, it is found under the Solver's boxes
// that name it, nearest first, told as the type it is (the relaxed puzzle's
// window, which the board's own type finds too, is Relaxed; the board's own
// search, which Relaxed finds too, is Optimized Paths), with the storage
// those boxes find it in and the boxes that differ. Nothing where the
// options name it, where no box names it (an A/B switch), or with nothing
// paused.
TEST_CASE("sliding: the paused search the options do not name is found by its boxes",
          "[sliding][cells][relaxed][resume][slow]") {
  const ScratchDir scratch("slide_found_saved");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = deepCellBoard(10);
  REQUIRE(slideGridFor(g.puz, g.pr()).size == 3);
  Problem& pr = g.puz.getProblem(0);
  // the Solver's options: nested slides, optimized paths on the board's grid
  SlidingOptions optimized;
  optimized.nested = true;
  optimized.optimizedPaths = true;
  optimized.workDir = dir.string();
  SlidingOptions relaxed = optimized;
  relaxed.relaxedPuzzle = true;
  SlidingOptions full = optimized;
  full.optimizedPaths = false;
  // a search saved 4 moves deep with these options
  const auto save = [&](SlidingOptions o) {
    std::filesystem::remove_all(dir);
    o.grid = o.optimizedPaths ? 3 : 0;
    SlideSearch s = solveSearch(o, dir);
    s.maxDepth = 4;
    CHECK_FALSE(findSlidePath(g.puz, pr, *g.start, s).has_value());
    REQUIRE(s.saved);
  };
  const auto differ = [](const SlideFound& f) {
    return std::vector<std::string>(f.differ.begin(), f.differ.end());
  };
  using Labels = std::vector<std::string>;

  // nothing paused: nothing found
  save(relaxed);
  CHECK_FALSE(foundSaved(g.puz, pr, optimized).has_value());
  pr.addPending(PendingAssembly{*g.start, false, 0, 0});

  {
    INFO("the relaxed puzzle's search keeping every level, the box off");
    CHECK_FALSE(foundSaved(g.puz, pr, relaxed).has_value());
    const std::optional<SlideFound> f = foundSaved(g.puz, pr, optimized);
    REQUIRE(f.has_value());
    CHECK(f->type == SlideSearchType::Relaxed);
    CHECK(f->storage == SlideSavedAs::Full);
    CHECK(f->options.relaxedPuzzle);
    CHECK(f->options.nested);
    CHECK(f->options.optimizedPaths);
    CHECK(differ(*f) == Labels{"the relaxed puzzle"});
    CHECK(pendingSavedAs(g.puz, pr, f->options) == f->storage);
    // (its folder: the problem's only saved search)
    CHECK(f->folders == savedFolders(g.puz, pr, dir.string()));
    CHECK(f->folders.size() == 1);
  }
  {
    INFO("the relaxed puzzle's window, a full search asked");
    save(relaxedNewest(optimized));
    // (the board's own type with every level finds it: Efficiency mode's)
    CHECK_FALSE(foundSaved(g.puz, pr, optimized).has_value());
    const std::optional<SlideFound> f = foundSaved(g.puz, pr, full);
    REQUIRE(f.has_value());
    CHECK(f->type == SlideSearchType::Relaxed);
    CHECK(f->storage == SlideSavedAs::Efficiency);
    CHECK(f->options.relaxedPuzzle);
    CHECK(differ(*f) == Labels{"optimized paths", "the relaxed puzzle"});
    CHECK(pendingSavedAs(g.puz, pr, f->options) == f->storage);
  }
  {
    INFO("the board's own search on the grid");
    save(optimized);
    // (Relaxed finds it too: Continue then asks whether to switch)
    CHECK_FALSE(foundSaved(g.puz, pr, relaxed).has_value());
    std::optional<SlideFound> f = foundSaved(g.puz, pr, full);
    REQUIRE(f.has_value());
    CHECK(f->type == SlideSearchType::Optimized);
    CHECK(f->storage == SlideSavedAs::Full);
    CHECK_FALSE(f->options.relaxedPuzzle);
    CHECK(differ(*f) == Labels{"optimized paths"});
    // Relaxed with vertical moves: the box nearer, Relaxed with them off,
    // finds the board's own search too, but is not its type
    SlidingOptions vertical = relaxed;
    vertical.verticalMoves = true;
    f = foundSaved(g.puz, pr, vertical);
    REQUIRE(f.has_value());
    CHECK(f->type == SlideSearchType::Optimized);
    CHECK_FALSE(f->options.relaxedPuzzle);
    CHECK_FALSE(f->options.verticalMoves);
    CHECK(differ(*f) == Labels{"vertical moves", "the relaxed puzzle"});
    // the last run's options first, where a run is paused in memory
    f = foundSaved(g.puz, pr, vertical, &optimized);
    REQUIRE(f.has_value());
    CHECK(differ(*f) == Labels{"vertical moves", "the relaxed puzzle"});
    // its own options, and other options that name it: nothing found
    CHECK_FALSE(foundSaved(g.puz, pr, optimized).has_value());
    SlidingOptions same = optimized;
    same.compression = 3;
    same.mirroredOrientations = true;  // (only with anyOrientation)
    CHECK_FALSE(foundSaved(g.puz, pr, same).has_value());
  }
  {
    INFO("named by an A/B switch no box sets");
    SlidingOptions apart = optimized;
    apart.likePiecesApart = true;
    save(apart);
    CHECK(pendingSavedAs(g.puz, pr, optimized) == SlideSavedAs::None);
    CHECK_FALSE(foundSaved(g.puz, pr, optimized).has_value());
  }
  std::filesystem::remove_all(dir);
  CHECK_FALSE(foundSaved(g.puz, pr, optimized).has_value());
}

// A switch to newest moves only on a board with no cell model, asked with
// the relaxed puzzle or ranked keys that the board cannot have (Efficiency
// mode, the relaxed puzzle with newest moves only): before, the window was
// named with them and looked for a saved search named so, found none and was
// refused; now the board's own saved search, named without them, in the same
// keys, is made into the window by links, as Continue's plan says, and goes
// on to the full search's moves.
TEST_CASE("sliding: a switch asked with ranked keys or the relaxed puzzle on a board with no cell "
          "model links the board's own levels",
          "[sliding][cells][window][carry][resume]") {
  const ScratchDir scratch("slide_model_plain_link");
  const std::filesystem::path dir = scratch.path() / "work";
  const GridBoard g = settledHeartBoard(kHeartSeeds[0]);
  const SlidingOptions o = modelOptions(3, dir);
  SlideSearch whole = solveSearch(o, {});
  const std::optional<Separation> fewest = findSlidePath(g.puz, g.pr(), *g.start, whole);
  REQUIRE(fewest.has_value());
  REQUIRE(fewest->getMoves() >= 6);
  SlidingOptions efficient = o;
  efficient.efficiency = true;
  SlidingOptions ranked = o;
  ranked.ranked = true;
  ranked.newestOnly = true;
  for (const SlidingOptions& asked : {efficient, relaxedNewest(o), ranked}) {
    std::filesystem::remove_all(dir);
    SlideSearch full = solveSearch(o, dir);
    full.maxDepth = 4;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, full).has_value());
    REQUIRE(full.outcome == SlideOutcome::Stopped);
    REQUIRE(full.saved);
    CHECK_FALSE(full.rankedKeys);
    const std::string fullFolder = (dir / searchName(g.puz, g.pr(), *g.start, full).folder).string();
    SlidingOptions from = asked;
    from.windowFromSaved = true;
    SlideSearch planned = solveSearch(from, dir);
    planned.resume = true;
    const SlideCarryPlan plan = slideCarryPlan(g.puz, g.pr(), *g.start, planned);
    CHECK(plan.carryOn == SlideCarryOn::Linked);
    CHECK(plan.from == fullFolder);
    REQUIRE(plan.freeDisk.has_value());
    CHECK(plan.freeDisk->window == kSlideEfficiencyWindow);
    SlideSearch w = solveSearch(from, dir);
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, w);
    CHECK_FALSE(w.fromSavedRefused);
    CHECK(w.error.empty());
    CHECK(w.convertedFrom == fullFolder);
    CHECK_FALSE(w.rankedKeys);
    CHECK_FALSE(w.relaxedSearch);
    REQUIRE(path.has_value());
    CHECK(path->getMoves() == fewest->getMoves());
    // (no longer needed, the saved search was deleted, and the window's own
    // folder with its path)
    CHECK(foldersIn(dir).empty());
  }
  std::filesystem::remove_all(dir);
}

// Where the relaxed puzzle's start is its goal (pocket board 1035: the two
// differ only by the stops of small pieces alone in their cells), its search
// ends at once with the start alone. A switch to the relaxed puzzle, from a
// saved search that keeps every level or from one with a window, is no
// longer made there: nothing is written, Continue's plan has nothing to
// make, the disk stop offers no relaxed switch, and the path is the relaxed
// puzzle's of no moves replayed on the board. Before, the switch wrote its
// window and the search left it behind.
TEST_CASE("sliding: no switch to the relaxed puzzle where its start is its goal",
          "[sliding][cells][window][carry][relaxed][resume]") {
  const ScratchDir scratch("slide_model_relaxed_goal");
  const std::filesystem::path dir = scratch.path() / "work";
  bool made = false;
  const GridBoard g = pocketBoard(1035, made);
  REQUIRE(made);
  const SlidingOptions o = modelOptions(3, dir);
  SlideSearch whole = solveSearch(o, {});
  const std::optional<Separation> fewest = findSlidePath(g.puz, g.pr(), *g.start, whole);
  REQUIRE(fewest.has_value());
  REQUIRE(fewest->getMoves() >= 2);
  SlideSearch relaxedAlone = solveSearch(relaxedNewest(o), {});
  REQUIRE(findSlidePath(g.puz, g.pr(), *g.start, relaxedAlone).has_value());
  REQUIRE(relaxedAlone.relaxedSearch);
  REQUIRE(relaxedAlone.relaxedMoves == 0);
  SlidingOptions newest = o;
  newest.newestOnly = true;
  for (const bool fromWindow : {false, true}) {
    INFO((fromWindow ? "from a search with a window" : "from a search that keeps every level"));
    std::filesystem::remove_all(dir);
    SlideSearch saved = solveSearch(fromWindow ? newest : o, dir);
    saved.maxDepth = 1;
    CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, saved).has_value());
    REQUIRE(saved.outcome == SlideOutcome::Stopped);
    REQUIRE(saved.saved);
    const std::set<std::string> folders = foldersIn(dir);
    REQUIRE(folders.size() == 1);
    const std::map<std::string, FileSnapshot> was = snapshot(dir / *folders.begin());
    SlidingOptions asked = relaxedNewest(o);
    asked.windowFromSaved = true;
    asked.relaxedFromWindow = fromWindow;
    SlideSearch planned = solveSearch(asked, dir);
    planned.resume = true;
    const SlideCarryPlan plan = slideCarryPlan(g.puz, g.pr(), *g.start, planned);
    CHECK(plan.carryOn == SlideCarryOn::None);
    if (!fromWindow) {
      // (and the disk stop of that search offers no relaxed switch)
      SlideDiskStop stop;
      freeDiskOffers(g.puz, g.pr(), *g.start, saved, stop);
      CHECK_FALSE(stop.freeDiskRelaxed.has_value());
    }
    SlideSearch s = solveSearch(asked, dir);
    s.keepSaved = false;
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
    REQUIRE(path.has_value());
    CHECK(s.outcome == SlideOutcome::Found);
    CHECK(s.convertedFrom.empty());
    CHECK(s.relaxedMoves == 0);
    CHECK(path->getMoves() == relaxedAlone.addedMoves);
    // nothing written, and the saved search as it was
    CHECK(foldersIn(dir) == folders);
    CHECK(snapshot(dir / *folders.begin()) == was);
  }
  std::filesystem::remove_all(dir);
}

// Each switch the API now asks for through the search type and its storage,
// through the session as solve.continue asks for it after a pause: the
// board's own window of 3 (Free Disk and Continue: newestOnly,
// windowFromSaved, freeDisk), the relaxed puzzle's (relaxedPuzzle as well),
// a full search's window of 4 (no grid), and the later relaxed switch from
// a paused search with newest moves only (relaxedFromWindow). Each is told
// before (pendingCarryPlan, pendingSavedAs), refused without the switch and
// accepted with it (resumeRefusal), its source found (carrySource); Abort
// once the search made has begun throws away only that search, the paused
// one kept as it was and the solve paused; Continue then carries it on to
// the path, the search it was made from deleted once no longer needed and
// told so in the note and the progress (for the later relaxed switch as the
// search that kept only its newest 3 levels); and the options of the search
// made carry it on from then on.
TEST_CASE("sliding session: each switch the API asks for is accepted and kept by Abort and "
          "carried on",
          "[sliding][session][cells][window][carry][resume][parallel]") {
  const ScratchDir scratch("slide_model_session");
  const std::filesystem::path dir = scratch.path() / "work";
  struct Kind {
    const char* what;
    int grid;
    bool fromWindow;
    bool relaxed;
    SlideCarryOn carryOn;
    unsigned int window;
    const char* refused;
  };
  const Kind kind = GENERATE(
      Kind{"the board's own window of 3", 3, false, false, SlideCarryOn::Linked, 3,
           "(the window of levels)"},
      Kind{"the relaxed puzzle's", 3, false, true, SlideCarryOn::Relaxed, 3,
           "(the window of levels, the relaxed puzzle)"},
      Kind{"a full search's window of 4", 0, false, false, SlideCarryOn::Linked, 4,
           "(the window of levels)"},
      Kind{"the later relaxed switch", 3, true, true, SlideCarryOn::Relaxed, 3,
           "(the relaxed puzzle)"});
  INFO(kind.what);
  GridBoard g = deepCellBoard(10);
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding = modelOptions(kind.grid, dir);
  // the paused run's options, the options of the search the switch makes,
  // and Continue's
  SolveOptions paused = o;
  paused.sliding.newestOnly = kind.fromWindow;
  SolveOptions made = o;
  made.sliding.newestOnly = true;
  made.sliding.relaxedPuzzle = kind.relaxed;
  SolveOptions asked = made;
  asked.sliding.windowFromSaved = true;
  asked.sliding.freeDisk = !kind.fromWindow;
  asked.sliding.relaxedFromWindow = kind.fromWindow;

  SolveOptions stop = paused;
  stop.sliding.maxDepth = 6;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
  const std::string source = savedFolders(g.puz, pr, dir.string()).front();
  const std::map<std::string, FileSnapshot> was = snapshot(source);

  // told before, by the switch's own plan
  const SlideCarryPlan plan = pendingCarryPlan(g.puz, pr, asked.sliding);
  CHECK(plan.carryOn == kind.carryOn);
  CHECK(plan.from == source);
  CHECK(plan.window == (kind.fromWindow ? kSlideEfficiencyWindow : 0U));
  CHECK(plan.why.empty());
  if (!kind.fromWindow) {
    REQUIRE(plan.freeDisk.has_value());
    CHECK(plan.freeDisk->window == kind.window);
    CHECK(plan.freeDisk->helps);
    CHECK_FALSE(plan.freeDisk->cuts);
  }
  CHECK(pendingSavedAs(g.puz, pr, made.sliding) ==
        (kind.fromWindow ? SlideSavedAs::Window : SlideSavedAs::Full));
  // refused without the switch, accepted with it
  const std::string refused = s.resumeRefusal(made);
  CHECK(refused.find(kind.refused) != std::string::npos);
  CHECK(refused.find("Efficiency mode") == std::string::npos);
  CHECK(s.resumeRefusal(asked).empty());
  CHECK(s.resumeRefusal(paused).empty());
  REQUIRE(pr.getPending().size() == 1);
  const SlideCarrySource from =
      carrySource(g.puz, pr, pr.getPending().front().assembly, asked.sliding);
  CHECK(from.full == source);
  CHECK(from.fromWindow == (kind.fromWindow ? kSlideEfficiencyWindow : 0U));
  CHECK_FALSE(from.window.empty());

  // aborted once the search made from it has begun: only that one goes
  {
    std::atomic<bool> abortAsked{false};
    std::atomic<bool> keeps{false};
    SolveSessionTestAccess::onLog(s, [&](LogLevel, const std::string& line) {
      if (line.starts_with("The slide search runs in ")) {
        if (!abortAsked.exchange(true)) {
          keeps.store(s.slideAbortKeepsPaused());
        }
        SolveSessionTestAccess::requestAbort(s);
      }
    });
    REQUIRE(s.setOptions(asked).has_value());
    REQUIRE(s.resume().has_value());
    s.wait();
    SolveSessionTestAccess::onLog(s, nullptr);
    CHECK(abortAsked.load());
    CHECK(keeps.load());
    s.abort();
    CHECK(s.state() == SolveState::Paused);
    CHECK(s.note().starts_with("The search the switch made was aborted and deleted."));
    CHECK(pr.getPending().size() == 1);
    CHECK(savedFolders(g.puz, pr, dir.string()) == std::vector<std::string>{source});
    CHECK(snapshot(source) == was);
  }

  // carried on, the search it was made from deleted once no longer needed
  SolveOptions some = asked;
  some.sliding.maxDepth = 9;
  REQUIRE(s.setOptions(some).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  const std::vector<std::string> now = savedFolders(g.puz, pr, dir.string());
  REQUIRE(now.size() == 1);
  CHECK(now.front() == from.window);
  CHECK_FALSE(std::filesystem::exists(source));
  const std::string which = kind.fromWindow
                                ? "The search that kept only its newest 3 levels at each end ("
                                : "The search that kept every level (";
  CHECK(s.note().find(which) != std::string::npos);
  CHECK(s.note().find(source + ") is no longer needed and was deleted.") != std::string::npos);
  CHECK(s.progress().slideFreedFolder == source);
  CHECK(s.progress().slideFreedWindow == (kind.fromWindow ? kSlideEfficiencyWindow : 0U));
  // from then on the options of the search made carry it on, and those of
  // the search it was made from would begin beside it
  CHECK(pendingSavedAs(g.puz, pr, made.sliding) == SlideSavedAs::Efficiency);
  CHECK(s.resumeRefusal(made).empty());
  CHECK_FALSE(s.resumeRefusal(paused).empty());
  CHECK(carrySource(g.puz, pr, pr.getPending().front().assembly, made.sliding).full.empty());
  SolveOptions more = made;
  more.sliding.maxDepth = 11;
  REQUIRE(s.setOptions(more).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  CHECK((s.state() == SolveState::Paused || s.state() == SolveState::Finished));
  CHECK(std::ranges::none_of(s.takeLog(), [](const LogLine& l) {
    return l.text.find("other search options") != std::string::npos;
  }));
  s.abort();
  std::filesystem::remove_all(dir);
}

// The later relaxed switch on a board of three empty cells (turningHeartBoard)
// is asked for and refused with why: told before (pendingCarryPlan's why,
// sliding.resumeAdvice's carryWhy), accepted by Continue's refusal (the
// switch says why itself), and the run refused before anything is written:
// the solve paused with the switch's words in its note, the search with the
// window as it was, carried on as it is with the options it was saved with.
TEST_CASE("sliding session: the later relaxed switch refused on a board of three empty cells says "
          "why",
          "[sliding][session][cells][window][carry][resume]") {
  const ScratchDir scratch("slide_model_session_refused");
  const std::filesystem::path dir = scratch.path() / "work";
  GridBoard g = turningHeartBoard();
  Problem& pr = g.puz.getProblem(0);
  SolveOptions o;
  o.disassemble = true;
  o.reduce = false;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding = modelOptions(3, dir);
  o.sliding.newestOnly = true;
  SolveOptions asked = o;
  asked.sliding.relaxedPuzzle = true;
  asked.sliding.windowFromSaved = true;
  asked.sliding.relaxedFromWindow = true;
  SolveOptions stop = o;
  stop.sliding.maxDepth = 6;
  SolveSession s(g.puz, pr, stop);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(savedFolders(g.puz, pr, dir.string()).size() == 1);
  const std::string window = savedFolders(g.puz, pr, dir.string()).front();
  const std::map<std::string, FileSnapshot> was = snapshot(window);
  const SlideCarryPlan plan = pendingCarryPlan(g.puz, pr, asked.sliding);
  CHECK(plan.carryOn == SlideCarryOn::None);
  CHECK(plan.why.find("and the board has 3 empty cells") != std::string::npos);
  CHECK(s.resumeRefusal(asked).empty());
  REQUIRE(s.setOptions(asked).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  CHECK(s.state() == SolveState::Paused);
  CHECK(s.note().find(plan.why) != std::string::npos);
  CHECK(savedFolders(g.puz, pr, dir.string()) == std::vector<std::string>{window});
  CHECK(snapshot(window) == was);
  // carried on as it is with the options it was saved with
  CHECK(s.resumeRefusal(o).empty());
  SolveOptions further = o;
  further.sliding.maxDepth = 7;
  REQUIRE(s.setOptions(further).has_value());
  REQUIRE(s.resume().has_value());
  s.wait();
  CHECK(s.state() == SolveState::Paused);
  CHECK(savedFolders(g.puz, pr, dir.string()) == std::vector<std::string>{window});
  s.abort();
  std::filesystem::remove_all(dir);
}

// What the list of changes since the save tells of a problem's saved
// searches (changes since save, stage 4; app/unsaved_changes.h): every
// folder of the problem's and no other problem's, a level that a search
// made by a switch holds with the search it was made from once (decisions
// 0053 and 0055), the levels in an offload folder with them (decisions
// 0050 and 0054), and how deep the deepest of them is.
TEST_CASE("sliding: what a problem's saved searches hold, with a search made from another and "
          "an offload folder",
          "[sliding][saved][offload][changes]") {
  const ScratchDir scratch("slide_saved_summary");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path nas = std::filesystem::absolute(scratch.path() / "nas");
  const SlideFixture f = slideFixture(4, 5, kKlotski);
  const std::uint64_t key = savedSearchesKey(f.puz, f.pr());
  REQUIRE(key != 0);
  const auto fileOf = [](const std::filesystem::path& p, std::size_t n) {
    std::ofstream out(p, std::ios::binary);
    out << std::string(n, 'k');
  };
  const auto stateBytes = [](const std::filesystem::path& folder) {
    return std::filesystem::file_size(folder / "state.bin");
  };
  // nothing saved; no folder to look in
  CHECK(savedSummary(f.puz, f.pr(), work.string()).folders.empty());
  CHECK(savedSummary(f.puz, f.pr(), work.string()).bytes == 0);
  CHECK(savedSummary(f.puz, f.pr(), "").folders.empty());

  // the search that keeps every level, 9 moves deep (5 + 4)
  const std::filesystem::path full = work / "slide-00000000000000aa";
  std::filesystem::create_directories(full);
  sliding::detail::SavedSearch st;
  st.problemKey = key;
  st.searchKey = 0xaa;
  st.nested = true;
  st.bidirectional = true;
  st.side[0] = {5, "000010.keys", "000011.keys", {{1, "000001.keys"}, {2, "000002.keys"}}, {}};
  st.side[1] = {4, "000012.keys", "000013.keys", {{1, "000003.keys"}}, {}};
  REQUIRE(sliding::detail::writeState(full, st));
  fileOf(full / "000001.keys", 1000);
  fileOf(full / "000002.keys", 2000);
  fileOf(full / "000011.keys", 4000);
  {
    const SlideSaved one = savedSummary(f.puz, f.pr(), work.string());
    CHECK(one.folders == std::vector<std::string>{full.string()});
    CHECK(one.offloaded == 0);
    CHECK(one.bytes == 7000 + stateBytes(full));
    CHECK(one.depth == std::array<unsigned int, 2>{5, 4});
    CHECK(one.bothEnds);
  }

  // The search made from it, 11 moves deep (6 + 5): two of its levels are
  // the full search's files under a second name, one is its own, and an
  // older one is in its offload folder.
  const std::filesystem::path made = work / "slide-00000000000000bb";
  const std::filesystem::path away = nas / made.filename();
  std::filesystem::create_directories(made);
  std::filesystem::create_directories(away);
  sliding::detail::SavedSearch next = st;
  next.searchKey = 0xbb;
  next.side[0] = {6, "000002.keys", "000011.keys", {{3, "000020.keys"}}, {1}};
  next.side[1] = {5, "000012.keys", "000021.keys", {}, {}};
  next.offloadDirs = {away.string()};
  REQUIRE(sliding::detail::writeState(made, next));
  std::error_code ec;
  std::filesystem::create_hard_link(full / "000002.keys", made / "000002.keys", ec);
  if (ec) {
    SKIP("no hard links in the temp folder: " << ec.message());
  }
  std::filesystem::create_hard_link(full / "000011.keys", made / "000011.keys", ec);
  REQUIRE_FALSE(ec);
  fileOf(made / "000021.keys", 300);
  fileOf(away / "000020.keys", 50000);
  // another problem's search, and a folder without a state that reads: not this problem's
  const std::filesystem::path other = work / "slide-00000000000000cc";
  std::filesystem::create_directories(other);
  sliding::detail::SavedSearch theirs = st;
  theirs.problemKey = key + 1;
  theirs.searchKey = 0xcc;
  REQUIRE(sliding::detail::writeState(other, theirs));
  fileOf(other / "000001.keys", 900000);
  std::filesystem::create_directories(work / "slide-00000000000000dd");
  fileOf(work / "slide-00000000000000dd" / "state.bin", 64);
  {
    const SlideSaved all = savedSummary(f.puz, f.pr(), work.string());
    // the offload folder last
    CHECK(all.folders == std::vector<std::string>{full.string(), made.string(), away.string()});
    CHECK(all.offloaded == 1);
    CHECK(all.bytes == 7000 + stateBytes(full) + stateBytes(made) + 300 + 50000);
    // the deeper of the two
    CHECK(all.depth == std::array<unsigned int, 2>{6, 5});
    CHECK(all.bothEnds);
    // the states alone, the files not looked at: the same but for the bytes
    const SlideSaved states = savedSummary(f.puz, f.pr(), work.string(), false);
    CHECK(states.folders == all.folders);
    CHECK(states.offloaded == 1);
    CHECK(states.depth == all.depth);
    CHECK(states.bytes == 0);
    // By the name alone (savedSummaryNamed: what the list looks under
    // where the problem has come to another name since): the same.
    const SlideSaved named = savedSummaryNamed(key, work.string());
    CHECK(named.folders == all.folders);
    CHECK(named.offloaded == all.offloaded);
    CHECK(named.bytes == all.bytes);
    CHECK(named.depth == all.depth);
    CHECK(named.bothEnds == all.bothEnds);
    CHECK(savedSummaryNamed(key, work.string(), false).bytes == 0);
    CHECK(savedSummaryNamed(key, work.string(), false).folders == all.folders);
    // the other problem's under its name; none under a name nothing has,
    // under the name 0 (no name) or without a folder to look in
    CHECK(savedSummaryNamed(key + 1, work.string()).folders ==
          std::vector<std::string>{other.string()});
    CHECK(savedSummaryNamed(key + 2, work.string()).folders.empty());
    CHECK(savedSummaryNamed(0, work.string()).folders.empty());
    CHECK(savedSummaryNamed(key, "").folders.empty());
  }
  // the offload folder not there (a drive not connected): its levels count
  // nothing, and the folder is still named
  std::filesystem::rename(nas, scratch.path() / "unplugged");
  {
    const SlideSaved all = savedSummary(f.puz, f.pr(), work.string());
    CHECK(all.folders.size() == 3);
    CHECK(all.offloaded == 1);
    CHECK(all.bytes == 7000 + stateBytes(full) + stateBytes(made) + 300);
  }
  // the first of the folders the deeper, and from the start alone
  st.side[0].depth = 12;
  st.side[1].depth = 0;
  st.bidirectional = false;
  REQUIRE(sliding::detail::writeState(full, st));
  {
    const SlideSaved all = savedSummary(f.puz, f.pr(), work.string());
    CHECK(all.depth == std::array<unsigned int, 2>{12, 0});
    CHECK_FALSE(all.bothEnds);
  }
  // a problem that comes to another key (here: another uid) finds none of them
  Puzzle edited = f.puz;
  edited.getProblem(0).renewUid();
  CHECK(savedSearchesKey(edited, edited.getProblem(0)) != key);
  CHECK(savedSummary(edited, edited.getProblem(0), work.string()).folders.empty());
  // ... which are still there, under the name the problem had
  CHECK(savedSummaryNamed(key, work.string()).folders.size() == 3);
  CHECK(savedSummaryNamed(key, work.string()).depth == std::array<unsigned int, 2>{12, 0});
}
