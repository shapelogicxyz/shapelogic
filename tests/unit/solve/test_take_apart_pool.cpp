// SPDX-License-Identifier: GPL-3.0-or-later
// The take-apart pool: assemblies taken apart on several threads give the
// results of one disassembler, in the order they were handed over or each
// as it is there; a stop gives back what was not taken apart; and the
// analysis's vector kernels give the moves of its scalar loops.

#include "../model/model_test_helpers.h"
#include "solve_test_helpers.h"

#include "shapelogic/base/stop.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/solve/assembler.h"
#include "shapelogic/solve/disassembler.h"
#include "shapelogic/solve/simd_bitset.h"
#include "shapelogic/solve/solver_type.h"
#include "shapelogic/solve/take_apart_pool.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace sl;

namespace {

// Every assembly of problem 0, found on one thread (so in a fixed order).
std::vector<Assembly> allAssemblies(Puzzle& puzzle) {
  const Problem& pr = puzzle.getProblem(0);
  std::unique_ptr<Assembler> assm = makeAssembler(puzzle, pr, SolverType::Classic);
  REQUIRE(assm->createMatrix({}, StopToken()) == AssemblerError::None);
  (void)assm->reduce(StopToken{});
  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    puzzle.getShape(i).initHotspot();
  }
  std::vector<Assembly> res;
  SearchOptions o;
  o.threads = 1;
  REQUIRE(assm->assemble(
              [&res](const Assembly& a) {
                res.push_back(a);
                return true;
              },
              o, StopToken{}) == RunEnd::Finished);
  return res;
}

// An assembly and what its take-apart found, as text.
std::string resultText(const Assembly& a, const TakeApartResult& r) {
  std::string text = test::fingerprint(a) + " ";
  if (!r.separation) {
    return text + (r.stopped ? "stopped" : "none");
  }
  return text + r.separation->movesText();
}

std::vector<std::string> oneAfterAnother(const Puzzle& puzzle, const std::vector<Assembly>& all,
                                         const DisassemblerOptions& options) {
  Disassembler d(puzzle, puzzle.getProblem(0), options);
  std::vector<std::string> texts;
  texts.reserve(all.size());
  for (const Assembly& a : all) {
    texts.push_back(resultText(a, d.disassemble(a)));
  }
  return texts;
}

std::vector<std::string> sideBySide(const Puzzle& puzzle, const std::vector<Assembly>& all,
                                    const TakeApartPoolOptions& options) {
  std::vector<std::string> texts;
  texts.reserve(all.size());
  TakeApartPool pool(puzzle, puzzle.getProblem(0), options,
                     [&texts](TakeApartTask& t, TakeApartResult& r) {
                       texts.push_back(resultText(t.assembly, r));
                     });
  for (const Assembly& a : all) {
    pool.submit(a);
  }
  pool.finish();
  CHECK(pool.submitted() == all.size());
  CHECK(pool.delivered() == all.size());
  // the workers are gone; what the disassemblers know can still be asked
  CHECK(pool.progress().empty());
  return texts;
}

// What came back for one assembly: handed over as number `number` (and as
// solution 2 * number + 1, to tell the two numbers apart).
struct Back {
  std::uint64_t number = 0;
  std::string text;
  bool stopped = false;
  std::uint64_t ns = 0;
};

// Every assembly through a pool that hands the results on as they come
// (from several threads at once: the result function locks), sorted by
// their numbers. `stop`, when given, is asked for once `stopAfter` results
// are back.
std::vector<Back> asTheyCome(const Puzzle& puzzle, const std::vector<Assembly>& all,
                             TakeApartPoolOptions options, StopSource* stop = nullptr,
                             std::size_t stopAfter = 0) {
  std::mutex mutex;
  std::vector<Back> back;
  bool numbersKept = true;
  options.ordered = false;
  TakeApartPool pool(
      puzzle, puzzle.getProblem(0), options,
      [&](TakeApartTask& t, TakeApartResult& r) {
        const std::lock_guard<std::mutex> lock(mutex);
        numbersKept = numbersKept && t.solutionNumber == 2 * t.assemblyNumber + 1;
        back.push_back(
            Back{t.assemblyNumber, resultText(t.assembly, r), r.stopped, t.takeApartNs});
        if (stop != nullptr && back.size() == stopAfter) {
          stop->request(StopKind::Pause);
        }
      },
      stop != nullptr ? stop->token() : StopToken{});
  if (stop != nullptr && stopAfter == 0) {
    stop->request(StopKind::Pause);
  }
  for (std::size_t i = 0; i < all.size(); i++) {
    pool.submit(all[i], i, 2 * i + 1);
  }
  pool.finish();
  CHECK(numbersKept);
  CHECK(pool.submitted() == all.size());
  CHECK(pool.delivered() == all.size());
  std::sort(back.begin(), back.end(),
            [](const Back& a, const Back& b) { return a.number < b.number; });
  return back;
}

}  // namespace

// Bermuda's result has a symmetry breaker (AGENTS.md: the parallel cases
// need one); Solid Six Piece Burrs and Demo Piece Generator have hundreds
// of small take-aparts, more than the pool holds unfinished at once;
// Pelikan Burr has a long one among short ones (the others wait for it);
// Hex Sticks is taken apart with the derived checks.
TEST_CASE("take-apart pool: the results of one disassembler, in the order handed over",
          "[solve][disasm][parallel]") {
  for (const char* file : {"Bermuda.xmpuzzle", "SolidSixPieceBurrs.xmpuzzle",
                           "DemoPieceGenerator.xmpuzzle", "PelikanBurr.xmpuzzle",
                           "HexSticks.xmpuzzle"}) {
    INFO(file);
    Puzzle puzzle = test::loadFixture(file);
    puzzle.getProblem(0).removeAllSolutions();
    const std::vector<Assembly> all = allAssemblies(puzzle);
    REQUIRE(!all.empty());

    const std::vector<std::string> expected = oneAfterAnother(puzzle, all, {});

    for (const unsigned int workers : {1U, 3U, 8U}) {
      INFO(workers << " workers");
      TakeApartPoolOptions plain;
      plain.workers = workers;
      CHECK(sideBySide(puzzle, all, plain) == expected);

      // beside a search with a thread limit, and with threads for the levels
      ThreadPool levels(4);
      TakeApartPoolOptions limited;
      limited.workers = workers;
      limited.besideSearch = 1;
      limited.searchCores = 3;
      limited.takeApart.pool = &levels;
      limited.takeApart.levelThreadCostUs = 0;
      CHECK(sideBySide(puzzle, all, limited) == expected);
    }
  }
}

// The solve session's way: no result waits for a long take-apart handed
// over before it, so they come in any order, each once, with the numbers
// it was handed over with.
TEST_CASE("take-apart pool: handed on as they come, every result once, with its numbers",
          "[solve][disasm][parallel]") {
  for (const char* file : {"Bermuda.xmpuzzle", "SolidSixPieceBurrs.xmpuzzle",
                           "DemoPieceGenerator.xmpuzzle", "PelikanBurr.xmpuzzle"}) {
    INFO(file);
    Puzzle puzzle = test::loadFixture(file);
    puzzle.getProblem(0).removeAllSolutions();
    const std::vector<Assembly> all = allAssemblies(puzzle);
    REQUIRE(!all.empty());

    const std::vector<std::string> expected = oneAfterAnother(puzzle, all, {});

    for (const unsigned int workers : {1U, 3U, 8U}) {
      INFO(workers << " workers");
      ThreadPool levels(4);
      TakeApartPoolOptions options;
      options.workers = workers;
      options.besideSearch = workers > 1 ? 2 : 1;
      options.searchCores = 2;
      options.takeApart.pool = &levels;
      const std::vector<Back> back = asTheyCome(puzzle, all, options);
      REQUIRE(back.size() == all.size());
      bool same = true;
      for (std::size_t i = 0; i < back.size(); i++) {
        same = same && back[i].number == i && back[i].text == expected[i] && !back[i].stopped;
      }
      CHECK(same);
    }
  }
}

// A stop loses nothing: what was taken apart by then comes back as it is,
// everything else as stopped (a take-apart cut short, or one not begun:
// no time spent on it), each once, whichever way the results are handed
// on; and more assemblies than the pool holds unfinished do not leave
// submit() waiting.
TEST_CASE("take-apart pool: a stop gives back what was not taken apart, as stopped",
          "[solve][disasm][parallel]") {
  Puzzle puzzle = test::loadFixture("SolidSixPieceBurrs.xmpuzzle");
  puzzle.getProblem(0).removeAllSolutions();
  const std::vector<Assembly> all = allAssemblies(puzzle);
  REQUIRE(all.size() > 500);
  const std::vector<std::string> expected = oneAfterAnother(puzzle, all, {});

  for (const std::size_t stopAfter : {std::size_t{0}, std::size_t{1}, std::size_t{100}}) {
    INFO("stopped after " << stopAfter << " results");
    TakeApartPoolOptions options;
    options.workers = 4;
    StopSource stop;
    const std::vector<Back> back = asTheyCome(puzzle, all, options, &stop, stopAfter);
    REQUIRE(back.size() == all.size());
    std::size_t done = 0;
    bool right = true;
    for (std::size_t i = 0; i < back.size(); i++) {
      right = right && back[i].number == i;
      if (back[i].stopped) {
        right = right && back[i].text == test::fingerprint(all[i]) + " stopped";
      } else {
        right = right && back[i].text == expected[i];
        done++;
      }
    }
    CHECK(right);
    CHECK(done >= stopAfter);
    CHECK(done < all.size());
    if (stopAfter == 0) {
      // stopped before the first was handed over: none was begun
      CHECK(done == 0);
      CHECK(std::all_of(back.begin(), back.end(), [](const Back& b) { return b.ns == 0; }));
    }
  }

  // in order, too: the stopped ones keep their places
  StopSource stop;
  stop.request(StopKind::Pause);
  std::vector<std::uint64_t> order;
  std::size_t stopped = 0;
  TakeApartPoolOptions options;
  options.workers = 3;
  TakeApartPool pool(
      puzzle, puzzle.getProblem(0), options,
      [&](TakeApartTask& t, TakeApartResult& r) {
        order.push_back(t.assemblyNumber);
        stopped += r.stopped && !r.separation ? std::size_t{1} : std::size_t{0};
      },
      stop.token());
  for (std::size_t i = 0; i < all.size(); i++) {
    pool.submit(all[i], i);
  }
  pool.finish();
  REQUIRE(order.size() == all.size());
  CHECK(std::is_sorted(order.begin(), order.end()));
  CHECK(stopped == all.size());
}

TEST_CASE("take-apart pool: an exception of the result function comes out of finish()",
          "[solve][disasm][parallel]") {
  Puzzle puzzle = test::loadFixture("DemoPieceGenerator.xmpuzzle");
  puzzle.getProblem(0).removeAllSolutions();
  const std::vector<Assembly> all = allAssemblies(puzzle);
  REQUIRE(all.size() > 600);

  for (const bool ordered : {true, false}) {
    INFO((ordered ? "in order" : "as they come"));
    TakeApartPoolOptions options;
    options.workers = 4;
    options.ordered = ordered;
    // whoever feeds the pool is told, once, on the thread it happened on
    std::atomic<unsigned int> told{0};
    options.onFailure = [&told] { told.fetch_add(1); };
    std::atomic<std::size_t> seen{0};
    TakeApartPool pool(puzzle, puzzle.getProblem(0), options,
                       [&seen](TakeApartTask&, TakeApartResult&) {
                         if (seen.fetch_add(1) + 1 == 100) {
                           throw std::runtime_error("the hundredth");
                         }
                       });
    // more than the pool holds unfinished: a submit() that waits must wake
    for (const Assembly& a : all) {
      pool.submit(a);
    }
    CHECK_THROWS_AS(pool.finish(), std::runtime_error);
    CHECK(told.load() == 1);
    if (ordered) {
      // one thread hands on at a time: nothing after the one that threw
      CHECK(seen.load() == 100);
    } else {
      CHECK(seen.load() >= 100);
      CHECK(seen.load() < all.size());
    }
  }
}

TEST_CASE("take-apart pool: destroyed without finish(), it drops what is left",
          "[solve][disasm][parallel]") {
  Puzzle puzzle = test::loadFixture("SolidSixPieceBurrs.xmpuzzle");
  puzzle.getProblem(0).removeAllSolutions();
  const std::vector<Assembly> all = allAssemblies(puzzle);

  std::size_t seen = 0;
  {
    TakeApartPoolOptions options;
    options.workers = 2;
    TakeApartPool pool(puzzle, puzzle.getProblem(0), options,
                       [&seen](TakeApartTask&, TakeApartResult&) { seen++; });
    for (std::size_t i = 0; i < 50 && i < all.size(); i++) {
      pool.submit(all[i]);
    }
  }
  CHECK(seen <= 50);

  // close() does the same, and may come after finish() or twice
  TakeApartPoolOptions options;
  options.workers = 2;
  std::size_t back = 0;
  TakeApartPool pool(puzzle, puzzle.getProblem(0), options,
                     [&back](TakeApartTask&, TakeApartResult&) { back++; });
  for (std::size_t i = 0; i < 50 && i < all.size(); i++) {
    pool.submit(all[i]);
  }
  pool.close();
  const std::size_t atClose = back;
  pool.close();
  CHECK(back == atClose);
  CHECK(back <= 50);
}

// How long a pool would take to finish what it has been handed (the drain
// a solve's save point waits for), worked out from made-up times: a pool
// scripted by its TakeApartTimes. New (docs/PLAN_REVIEW/
// SLIDE-RESUME-PAUSE-PLAN.md, step 4.8).
TEST_CASE("take-apart pool: the drain estimate of a scripted pool", "[solve][save]") {
  constexpr std::uint64_t kMs = 1'000'000;
  TakeApartTimes t;
  t.workers = 4;
  // nothing under way or waiting: there at once, however few have finished
  // (Audit S, finding 1: a run that had taken apart fewer than five was
  // "not known", and Save never asked it for a save point)
  CHECK(drainEstimateMs(t) == 0);
  t.finished = 4;
  t.finishedNs = 4 * 1000 * kMs;
  CHECK(drainEstimateMs(t) == 0);
  // fewer than five finished and one under way, or one waiting: their mean
  // is not trusted
  t.runningMs = {200};
  CHECK_FALSE(drainEstimateMs(t).has_value());
  t.runningMs = {};
  t.waiting = 1;
  CHECK_FALSE(drainEstimateMs(t).has_value());
  t.waiting = 0;
  t.finished = kTimedTakeAparts;
  t.finishedNs = 5 * 1000 * kMs;
  // a mean of 1 s: the longest rest of the take-aparts under way, each the
  // mean less what it has run
  t.runningMs = {200, 300};
  CHECK(drainEstimateMs(t) == 800);
  // but at least as long again as it has run: one past half the mean
  t.runningMs = {200, 900};
  CHECK(drainEstimateMs(t) == 900);
  // one past the mean is likely to run on: as long again as it has run, so
  // a long one makes the estimate long (Audit S, finding 6: it was due now)
  t.runningMs = {200, 900, 1500};
  CHECK(drainEstimateMs(t) == 1500);
  t.runningMs = {5000};
  CHECK(drainEstimateMs(t) == 5000);
  // (one that has run a brief save point's 3 minutes makes it long: Save
  // asks no save point it would wait for in vain)
  t.runningMs = {180'000};
  CHECK(drainEstimateMs(t) == 180'000);
  // nothing under way or waiting: there at once
  t.runningMs = {};
  CHECK(drainEstimateMs(t) == 0);
  // those waiting go to the first worker free: two workers, one free at
  // 600 ms and one now; three waiting end at 1000, 1600 and 2000 ms
  t.workers = 2;
  t.runningMs = {400};
  t.waiting = 3;
  CHECK(drainEstimateMs(t) == 2000);
  // on one worker they follow each other
  t.workers = 1;
  t.runningMs = {};
  t.waiting = 3;
  CHECK(drainEstimateMs(t) == 3000);
  // as many take-aparts under way as told, whatever the workers say
  t.workers = 1;
  t.runningMs = {100, 300};
  t.waiting = 0;
  CHECK(drainEstimateMs(t) == 900);
  t.workers = 0;
  t.runningMs = {};
  t.waiting = 2;
  CHECK(drainEstimateMs(t) == 2000);
  // take-aparts of microseconds: about nothing
  t.workers = 4;
  t.finishedNs = 5 * 3000;
  t.runningMs = {0, 0};
  t.waiting = 200;
  CHECK(drainEstimateMs(t) == 0);
}

// A pool's own times: each take-apart that ran to its end counted once, with
// the time it took (the time its result came back with), a stopped one not;
// read from another thread while the workers take apart (ThreadSanitizer),
// they only grow, and nothing is left once the pool is through.
TEST_CASE("take-apart pool: its times, as the workers take apart and once through",
          "[solve][save][parallel]") {
  Puzzle puzzle = test::loadFixture("SolidSixPieceBurrs.xmpuzzle");
  puzzle.getProblem(0).removeAllSolutions();
  const std::vector<Assembly> all = allAssemblies(puzzle);
  REQUIRE(all.size() > 500);

  for (const std::size_t stopAfter : {std::size_t{0}, std::size_t{150}}) {
    INFO((stopAfter == 0 ? "to the end" : "stopped part way"));
    std::mutex mutex;
    std::uint64_t ran = 0;
    std::uint64_t ranNs = 0;
    std::size_t back = 0;
    StopSource stop;
    TakeApartPoolOptions options;
    options.workers = 3;
    options.ordered = false;
    TakeApartPool pool(
        puzzle, puzzle.getProblem(0), options,
        [&](TakeApartTask& task, TakeApartResult& r) {
          const std::lock_guard<std::mutex> lock(mutex);
          if (!r.stopped) {
            ran++;
            ranNs += task.takeApartNs;
          }
          if (++back == stopAfter) {
            stop.request(StopKind::Pause);
          }
        },
        stop.token());
    std::atomic<bool> over{false};
    std::atomic<unsigned int> bad{0};
    std::thread reader([&] {
      std::uint64_t last = 0;
      while (!over.load()) {
        const TakeApartTimes t = pool.times();
        if (t.finished < last || t.workers != 3 || t.runningMs.size() > 3 ||
            t.finished + t.waiting + t.runningMs.size() > pool.submitted() + 3) {
          bad++;
        }
        last = t.finished;
        (void)drainEstimateMs(t);
        std::this_thread::yield();
      }
    });
    for (const Assembly& a : all) {
      pool.submit(a);
    }
    pool.finish();
    over.store(true);
    reader.join();
    CHECK(bad.load() == 0);
    const TakeApartTimes t = pool.times();
    CHECK(t.finished == ran);
    CHECK(t.finishedNs == ranNs);
    CHECK(t.runningMs.empty());
    CHECK(t.waiting == 0);
    if (stopAfter == 0) {
      CHECK(ran == all.size());
      CHECK(ranNs > 0);
      // through: there at once
      CHECK(drainEstimateMs(t) == 0);
    } else {
      // every result before the stop ran to its end
      CHECK(ran >= stopAfter);
      CHECK(ran < all.size());
    }
  }
}

// The fast analysis closes its matrix and makes its bit masks with vector
// instructions where there are any; the scalar loops give the same trees.
TEST_CASE("take-apart switches: the analysis's vector kernels change nothing",
          "[solve][disasm]") {
  for (const char* file : {"PelikanBurr.xmpuzzle", "SolidSixPieceBurrs.xmpuzzle",
                           "CubeInCage.xmpuzzle", "Prisgon.xmpuzzle", "HexSticks.xmpuzzle"}) {
    INFO(file);
    Puzzle puzzle = test::loadFixture(file);
    puzzle.getProblem(0).removeAllSolutions();
    std::vector<Assembly> all = allAssemblies(puzzle);
    if (all.size() > 60) {
      all.erase(all.begin() + 60, all.end());
    }

    DisassemblerOptions scalar;
    scalar.analysis.kernels = SimdKernels::none();
    DisassemblerOptions reference;
    reference.analysis.fast = false;

    const std::vector<std::string> expected = oneAfterAnother(puzzle, all, reference);
    CHECK(oneAfterAnother(puzzle, all, {}) == expected);
    CHECK(oneAfterAnother(puzzle, all, scalar) == expected);
  }
}
