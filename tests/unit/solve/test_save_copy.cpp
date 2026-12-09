// SPDX-License-Identifier: GPL-3.0-or-later
// The save copy of a solve session (SolveSession::saveCopy): a running
// problem as a file holds it, taken while the run goes on, for each family
// of solve; that a copy is a file state a later Continue carries on to the
// straight solve's results; and the save a sliding search makes at the end
// of its level when asked (SolveSession::saveSoon). New cases
// (docs/PLAN_REVIEW/SLIDE-RESUME-PAUSE-PLAN.md, steps 4.1 and 4.4): the
// original saved a puzzle only while no solve ran.
#include "../model/model_test_helpers.h"
#include "../scratch_dir.h"
#include "sliding_test_helpers.h"
#include "solve_session_test_access.h"
#include "solve_test_helpers.h"
#include "stacking_test_helpers.h"

#include "shapelogic/base/solve_state.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_progress.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using sl::test::ScratchDir;

namespace {

using Kind = SaveCopy::Kind;

// A fixture without what it was saved with: Solve starts from a clean slate.
Puzzle fresh(const std::string& name) {
  Puzzle p = test::loadFixture(name);
  p.getProblem(0).removeAllSolutions();
  return p;
}

// The puzzle saved and loaded again, as after quitting.
Puzzle reloaded(const Puzzle& p) {
  Result<Puzzle> r = io::parsePuzzle(io::writePuzzle(p));
  REQUIRE(r.has_value());
  return std::move(*r);
}

// What a file holds of a problem: its whole element, as the writer writes
// it. `in` is a puzzle with the problem's shapes that no run touches.
std::string textOf(const Puzzle& in, const Problem& pr) {
  return io::problemText(in, pr, io::kProblemAll);
}

// The same without the time used, which a copy taken while the run goes on
// has as of its own moment, and without the weights of the assembly
// search's tasks at the end of its position (the W numbers: what its
// progress is told from, which every run of the search scales anew, also
// one that stops before it searches; the position is the same).
std::string timeless(const Puzzle& in, const Problem& pr) {
  static const std::regex time(R"re( time(Ms)?="[0-9]+")re");
  static const std::regex weights(R"re( W[0-9\s]+</assembler>)re");
  return std::regex_replace(std::regex_replace(textOf(in, pr), time, ""), weights,
                            "</assembler>");
}

// A puzzle file that holds `copy` in the place of problem 0 of `in`, opened
// again: what a save made while the run went on gives a later session.
Puzzle opened(const Puzzle& in, const Problem& copy) {
  Puzzle q = in;
  q.getProblem(0) = copy;
  return reloaded(q);
}

// Carries the solve on until it has finished.
void solveToEnd(SolveSession& s) {
  for (unsigned int runs = 0; s.state() != SolveState::Finished; runs++) {
    REQUIRE(runs < 50);
    REQUIRE(s.resume().has_value());
    s.wait();
    REQUIRE(s.state() != SolveState::Error);
  }
}

// ---- the assembly family ---------------------------------------------------------

// What a finished solve found: the counts and the saved solutions, each as
// its assembly and level text (a multiset).
struct Totals {
  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;
  std::multiset<std::string> saved;
  bool operator==(const Totals&) const = default;
};

Totals totals(const Problem& pr) {
  REQUIRE(pr.getSolveState() == ProblemState::Solved);
  CHECK(pr.getPending().empty());
  Totals t;
  t.assemblies = pr.getNumAssemblies();
  t.solutions = pr.getNumSolutions();
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    const Solution& s = pr.getSavedSolution(i);
    const Disassembly* d = s.getDisassemblyInfo();
    t.saved.insert(test::fingerprint(s.getAssembly()) + " " +
                   (d != nullptr ? d->movesText() : std::string("-")));
  }
  return t;
}

Totals straight(const std::string& name, const SolveOptions& o) {
  Puzzle p = fresh(name);
  SolveSession s(p, p.getProblem(0), o);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  return totals(p.getProblem(0));
}

// The solve of `copy` (a save copy's problem, or the problem itself) from a
// file, carried on to its end: Continue where the file holds a solve, Solve
// where it holds none.
Totals carriedOn(const Puzzle& in, const Problem& copy, const SolveOptions& o) {
  Puzzle q = opened(in, copy);
  Problem& pr = q.getProblem(0);
  if (pr.getSolveState() != ProblemState::Solved) {
    SolveSession s(q, pr, o);
    if (pr.getSolveState() == ProblemState::Solving) {
      solveToEnd(s);
    } else {
      REQUIRE(s.start().has_value());
      s.wait();
      REQUIRE(s.state() == SolveState::Finished);
    }
  }
  return totals(pr);
}

// The ids of the saved solutions, in the list's order.
std::vector<std::uint64_t> idsOf(const Problem& pr) {
  std::vector<std::uint64_t> ids;
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    ids.push_back(pr.getSavedSolution(i).getId());
  }
  return ids;
}

// ---- the sliding family ----------------------------------------------------------

constexpr int kFilled = Voxel::kFilled;

unsigned int addBlock(Puzzle& puz, unsigned int w, unsigned int h) {
  const unsigned int id = puz.addShape(w, h, 1);
  for (unsigned int y = 0; y < h; y++) {
    for (unsigned int x = 0; x < w; x++) {
      puz.getShape(id).setState(x, y, 0, kFilled);
    }
  }
  return id;
}

// A 4x4 tray: piece A starts at (0,0) and must reach (3,3); a 2x2 block, a
// 1x2 bar and a unit piece have no stamps, so every layout of them is a
// start: 459 starts, of which some 350 take more than one move and some 130
// more than two (test_sliding_session.cpp's manyStarts with a block more:
// its searches are over in a move or two).
Puzzle manyStarts() {
  Puzzle puz{GridType(GridKind::Sliding)};
  const unsigned int trayId = sliding::addStartGoalShape(puz, 4, 4);
  const unsigned int a = addBlock(puz, 1, 1);
  const unsigned int b = addBlock(puz, 2, 2);
  const unsigned int c = addBlock(puz, 1, 2);
  const unsigned int d = addBlock(puz, 1, 1);
  Voxel& tray = puz.getShape(trayId);
  tray.setStartPiece(0, 0, 0, a + 1);
  tray.setGoalPiece(tray.getIndex(3, 3, 0), a + 1);
  sliding::syncSlidingProblems(puz);
  Problem& pr = puz.getProblem(0);
  for (const unsigned int s : {b, c, d}) {
    pr.setShapeMaximum(puz, s, 1);
    pr.setShapeMinimum(puz, s, 1);
  }
  return puz;
}

// Find Solutions of a sliding puzzle: its searches kept in `dir`, or in
// memory alone with none (a search that stops is then not saved, and its
// start is searched from the first move again).
SolveOptions slideSolve(unsigned int threads, const std::filesystem::path& dir = {}) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = threads;
  o.solutionLimit = 0;
  o.sliding.workDir = dir.string();
  return o;
}

// What a finished sliding solve found: the counts, each saved solution's
// finished picture with its moves, and (one assembly thread) its start.
struct SlideTotals {
  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;
  std::multiset<std::string> endings;
  std::multiset<std::string> starts;
  bool operator==(const SlideTotals&) const = default;
};

SlideTotals slideTotals(const Problem& pr, bool withStarts) {
  REQUIRE(pr.getSolveState() == ProblemState::Solved);
  CHECK(pr.getPending().empty());
  SlideTotals t;
  t.assemblies = pr.getNumAssemblies();
  t.solutions = pr.getNumSolutions();
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    const Solution& s = pr.getSavedSolution(i);
    REQUIRE(s.getDisassembly() != nullptr);
    t.endings.insert(sliding::finalPlacementKey(*s.getDisassembly()) + " " +
                     std::to_string(s.getDisassembly()->getMoves()));
    if (withStarts) {
      t.starts.insert(test::fingerprint(s.getAssembly()));
    }
  }
  return t;
}

SlideTotals straightSlide(Puzzle p, const SolveOptions& o, bool withStarts) {
  SolveSession s(p, p.getProblem(0), o);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  return slideTotals(p.getProblem(0), withStarts);
}

// The sliding solve of `copy` from a file, carried on to its end with
// nothing of its searches saved (a start that waits is searched from its
// first move).
SlideTotals slidOn(const Puzzle& in, const Problem& copy, unsigned int threads,
                   bool withStarts) {
  Puzzle q = opened(in, copy);
  Problem& pr = q.getProblem(0);
  if (pr.getSolveState() != ProblemState::Solved) {
    SolveSession s(q, pr, slideSolve(threads));
    if (pr.getSolveState() == ProblemState::Solving) {
      solveToEnd(s);
    } else {
      REQUIRE(s.start().has_value());
      s.wait();
      REQUIRE(s.state() == SolveState::Finished);
    }
  }
  return slideTotals(pr, withStarts);
}

// A session's slide searches watched (SolveSessionTestAccess::onSearch):
// each search of a run is counted and given the case's callbacks beside the
// session's own, on the search's thread, so that a copy is taken or a pause
// asked at a point of a move. The case sets them while no run is active.
struct Watch {
  explicit Watch(SolveSession& session) {
    SolveSessionTestAccess::onSearch(session, [this](sliding::SlideSearch& search) {
      const unsigned int k = searches.fetch_add(1);
      if (setUp) {
        setUp(search);
      }
      search.onDepth = [this, k, told = search.onDepth](std::uint64_t depth) {
        if (told) {
          told(depth);
        }
        if (onDepth) {
          onDepth(k, depth);
        }
      };
    });
  }
  // The searches set up so far (the case puts it back to 0 between runs).
  std::atomic<unsigned int> searches{0};
  // As a search is set up, before it begins.
  std::function<void(sliding::SlideSearch&)> setUp;
  // After the session was told that search `k` (from 0) is `depth` moves
  // deep.
  std::function<void(unsigned int k, std::uint64_t depth)> onDepth;
};

// A sliding solve of many starts with most of them waiting: a first run
// whose searches all stop after their first move (SlideSearch::maxDepth),
// the assembly search through. The run after it searches them with the
// assembler idle.
void allStartsWaiting(SolveSession& s, Watch& watch) {
  watch.setUp = [](sliding::SlideSearch& search) { search.maxDepth = 1; };
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  watch.setUp = nullptr;
  watch.searches.store(0);
}

// The depth a saved search stands at, both ends together, of the one search
// saved under `dir`; none when the folder holds no state.
std::optional<unsigned int> savedDepth(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> folders;
  if (std::filesystem::exists(dir)) {
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
      if (e.is_directory()) {
        folders.push_back(e.path());
      }
    }
  }
  if (folders.size() != 1 || !std::filesystem::exists(folders.front() / "state.bin")) {
    return std::nullopt;
  }
  sliding::detail::SavedSearch st;
  if (!sliding::detail::readState(folders.front(), st, true)) {
    return std::nullopt;
  }
  return st.side[0].depth + st.side[1].depth;
}

// ---- the stacking family ---------------------------------------------------------

// The classic Panex swap of n discs a tower (test_stacking.cpp's).
Puzzle panexSwap(unsigned int n) {
  using namespace sl::stacking;
  Puzzle puz{GridType(GridKind::Stacking)};
  RodSet& board = puz.getRodSet(0);
  board.rodCount = 3;
  board.growHeight = false;
  board.definedHeight = n;
  board.sizeMatters = false;
  board.panexColumns = true;
  Problem& pr = puz.getProblem(puz.addProblem());
  for (unsigned int side = 0; side < 2; side++) {
    for (unsigned int size = n; size >= 1; size--) {
      test::addSized(puz, pr, size);
    }
  }
  pr.setRodSetId(0);
  syncMaps(puz, pr);
  for (unsigned int i = 0; i < n; i++) {
    REQUIRE(placeDisk(puz, pr, false, i, 0).empty());
    REQUIRE(placeDisk(puz, pr, false, n + i, 2).empty());
    REQUIRE(placeDisk(puz, pr, true, n + i, 0).empty());
    REQUIRE(placeDisk(puz, pr, true, i, 2).empty());
  }
  REQUIRE(setupError(puz, pr).empty());
  return puz;
}

}  // namespace

// ---- no run -----------------------------------------------------------------------

TEST_CASE("save copy: with no run active the problem is its own copy", "[solve][save]") {
  Puzzle p = fresh("DemoPieceGenerator.xmpuzzle");
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  SolveSession s(p, p.getProblem(0), o);
  SaveCopy c = s.saveCopy();
  CHECK(c.kind == Kind::None);
  CHECK(c.problem == nullptr);
  CHECK(c.ageMs == 0);
  CHECK_FALSE(c.move.has_value());
  CHECK(c.why == SaveCopy::NoSavePoint::None);
  // nothing happens without a run
  s.saveSoon();

  // prepared and paused: the user's pause, the problem with its position
  REQUIRE(s.prepare().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  c = s.saveCopy();
  CHECK(c.kind == Kind::None);
  CHECK(c.problem == nullptr);

  // a save point: the problem is the solve as it stands now
  for (int tries = 0; tries < 50; tries++) {
    REQUIRE(s.resume().has_value());
    while (isActive(s.state())) {
      s.pauseAtSavePoint();
      std::this_thread::yield();
    }
    s.wait();
    if (s.state() == SolveState::Finished) {
      break;
    }
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(s.progress().atSavePoint);
    c = s.saveCopy();
    CHECK(c.kind == Kind::Now);
    CHECK(c.problem == nullptr);
    CHECK(c.assemblies == p.getProblem(0).getNumAssemblies());
    CHECK(c.solutions == p.getProblem(0).getNumSolutions());
    CHECK(c.saved == p.getProblem(0).getNumberOfSavedSolutions());
    if (c.solutions > 0) {
      break;
    }
  }

  // finished: nothing special
  solveToEnd(s);
  c = s.saveCopy();
  CHECK(c.kind == Kind::None);
  CHECK(c.problem == nullptr);
  CHECK(c.assemblies == 928);
  CHECK(c.solutions == 927);
}

// ---- the assembly family ----------------------------------------------------------

// A Solve of a problem that holds an earlier solve: until the run has a
// save point behind it, a file saved meanwhile holds the problem as it was
// before Solve, the earlier results with it, whatever the run has found.
TEST_CASE("save copy: before the first save point a file holds the problem as before Solve",
          "[solve][save][parallel]") {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  const Totals expected = straight("DemoPieceGenerator.xmpuzzle", o);
  // an earlier solve, finished, with its solutions
  Puzzle p = fresh("DemoPieceGenerator.xmpuzzle");
  SolveSession s(p, p.getProblem(0), o);
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  const Puzzle ref = p;
  const std::string before = textOf(ref, ref.getProblem(0));
  REQUIRE(ref.getProblem(0).getSolveState() == ProblemState::Solved);
  REQUIRE(ref.getProblem(0).getNumberOfSavedSolutions() > 0);

  // Solve again
  REQUIRE(s.start().has_value());
  unsigned int copies = 0;
  unsigned int preparing = 0;
  std::shared_ptr<const Problem> held;
  for (;;) {
    const SaveCopy c = s.saveCopy();
    if (c.kind == Kind::None) {
      break;
    }
    REQUIRE(c.kind == Kind::Left);
    REQUIRE(c.problem != nullptr);
    // one problem, shared: never copied again, never changed
    if (held) {
      REQUIRE(c.problem == held);
    }
    held = c.problem;
    if (c.why == SaveCopy::NoSavePoint::Preparing) {
      preparing++;
    } else {
      CHECK(c.why == SaveCopy::NoSavePoint::None);
    }
    CHECK(c.assemblies == ref.getProblem(0).getNumAssemblies());
    CHECK(c.saved == ref.getProblem(0).getNumberOfSavedSolutions());
    copies++;
  }
  s.wait();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(totals(p.getProblem(0)) == expected);
  REQUIRE(copies > 0);
  REQUIRE(held != nullptr);
  CHECK(textOf(ref, *held) == before);
  INFO(copies << " copies, " << preparing << " while preparing");
  // what the file holds is the earlier solve, whole
  const Puzzle q = opened(ref, *held);
  CHECK(textOf(q, q.getProblem(0)) == before);
}

// A solve carried on after a save point or a pause: a file saved while the
// run goes on holds the solve exactly as a save before the run would have
// written it, the solutions in their order then, whatever the run has
// since thinned out, pushed past the limit or sorted; and a Continue of
// that file ends as the straight solve.
TEST_CASE("save copy: a run carried on gives the solve as its last pause left it",
          "[solve][save][parallel]") {
  struct Case {
    const char* what;
    bool takeApart;
    unsigned int threads;
    SolutionOrder order;
    unsigned int limit;
    bool keepAssemblies;
    int liveSort;
    std::size_t chunk;
    // solutions found (or assemblies, without a take-apart) before the pause
    unsigned int pauseAfter;
    // the run removes solutions the pause left (a limit)
    bool removes;
  };
  const Case cases[] = {
      // the best 10 by moves: a better one pushes one of the pause's out
      {"limit 10 by moves", true, 2, SolutionOrder::Moves, 10, false, -1, std::size_t{4} << 20, 12,
       true},
      // every solution kept, sorted by the user while the run goes on,
      // copied one solution a hold of the lock
      {"no limit, sorted live", true, 2, SolutionOrder::Moves, 0, false, 0, 1, 40, false},
      // assemblies only, thinned evenly as they pass the limit
      {"20 assemblies, thinned", false, 1, SolutionOrder::Unsorted, 20, false, -1, 1, 15, true},
      // the assemblies that do not come apart kept below the solutions
      {"limit 12 with kept assemblies", true, 2, SolutionOrder::Level, 12, true, -1, 64, 14,
       true},
  };
  for (const Case& c : cases) {
    INFO(c.what);
    SolveOptions o;
    o.disassemble = c.takeApart;
    o.threads = c.threads;
    o.order = c.order;
    o.solutionLimit = c.limit;
    o.keepAssemblies = c.keepAssemblies;
    const Totals expected = straight("DemoPieceGenerator.xmpuzzle", o);

    bool afterRemoval = false;
    bool carried = false;
    for (int attempt = 0; attempt < 40 && !(carried && (afterRemoval || !c.removes)); attempt++) {
      Puzzle p = fresh("DemoPieceGenerator.xmpuzzle");
      const Puzzle ref = p;
      Problem& pr = p.getProblem(0);
      SolveSession s(p, pr, o);
      SolveSessionTestAccess::saveChunk(s, c.chunk);
      REQUIRE(s.start().has_value());
      // a save point some way in
      for (;;) {
        const SolveProgress now = s.progress();
        if (!isActive(now.state) ||
            (c.takeApart ? now.solutions : now.assemblies) >= c.pauseAfter) {
          break;
        }
        std::this_thread::yield();
      }
      while (isActive(s.state())) {
        s.pauseAtSavePoint();
        std::this_thread::yield();
      }
      s.wait();
      if (s.state() == SolveState::Finished) {
        continue;
      }
      REQUIRE(s.state() == SolveState::Paused);
      const std::string paused = textOf(ref, pr);
      const std::vector<std::uint64_t> ids = idsOf(pr);
      const std::set<std::uint64_t> idSet(ids.begin(), ids.end());
      if (ids.size() < 2) {
        continue;
      }

      if (c.liveSort >= 0) {
        s.setLiveSort(c.liveSort);
      }
      REQUIRE(s.resume().has_value());
      std::optional<SaveCopy> late;
      for (;;) {
        // (looked at first: a solution the pause left gone by now was gone
        // before the copy that follows was taken)
        const bool removed = s.readProblem([&idSet](const Problem& live) {
          std::size_t there = 0;
          for (unsigned int i = 0; i < live.getNumberOfSavedSolutions(); i++) {
            there += idSet.count(live.getSavedSolution(i).getId());
          }
          return there < idSet.size();
        });
        SaveCopy copy = s.saveCopy();
        if (copy.kind == Kind::None || copy.kind == Kind::Now) {
          break;
        }
        REQUIRE(copy.kind == Kind::SavePoint);
        REQUIRE(copy.problem != nullptr);
        REQUIRE(textOf(ref, *copy.problem) == paused);
        REQUIRE(idsOf(*copy.problem) == ids);
        CHECK(copy.saved == ids.size());
        CHECK(copy.why == SaveCopy::NoSavePoint::None);
        if (removed) {
          afterRemoval = true;
          late = std::move(copy);
        } else if (!late) {
          late = std::move(copy);
        }
      }
      s.wait();
      REQUIRE(s.state() == SolveState::Finished);
      CHECK(totals(pr) == expected);
      if (late) {
        carried = true;
        CHECK(carriedOn(ref, *late->problem, o) == expected);
      }
    }
    CHECK(carried);
    if (c.removes) {
      // a copy was taken after the run had removed a solution of the pause's
      CHECK(afterRemoval);
    }
  }
}

// A problem with a symmetry breaker (the rotation checks run on the worker
// threads), with another thread taking copies again and again, a solution
// a hold of the lock. Its search is short and has one assembly, after a
// preparing that takes longer and during which no save point can be asked
// for; so the search is run apart: Prepare leaves the solve paused before
// the search, and the copies taken beside the Continue's search are that
// solve. Every copy is a file state, and those carried on end as the
// straight solve.
TEST_CASE("save copy: copies taken beside an assembly run with a symmetry breaker",
          "[solve][save][parallel]") {
  SolveOptions o;
  o.disassemble = false;
  o.threads = 4;
  o.solutionLimit = 0;
  const Totals expected = straight("Bermuda.xmpuzzle", o);
  REQUIRE(expected.assemblies > 0);

  Puzzle p = fresh("Bermuda.xmpuzzle");
  const Puzzle ref = p;
  Problem& pr = p.getProblem(0);
  SolveSession s(p, pr, o);
  SolveSessionTestAccess::saveChunk(s, 1);
  const auto told = [&s, &ref] {
    return s.readProblem([&ref](const Problem& live) { return timeless(ref, live); });
  };
  // what a copy may hold: the problem as before a Solve (as it is at first
  // and as an abort leaves it; later the solve that finished before), and
  // the solve as a Prepare left it
  std::set<std::string> lefts{told()};
  std::set<std::string> prepared;

  // The copies of each run, looked at as they come (the copier is to be
  // back for the next one at once); the first of each sort kept, to compare
  // and carry on.
  std::atomic<bool> over{false};
  std::mutex keptMutex;
  std::vector<SaveCopy> kept;
  std::atomic<unsigned int> taken{0};
  std::atomic<unsigned int> bad{0};
  // (which sorts it has: the problem with nothing, with the solve that
  // finished before, and the prepared solve beside its search)
  std::atomic<bool> gotNone{false};
  std::atomic<bool> gotEarlier{false};
  std::atomic<bool> gotSolve{false};
  std::thread copier([&] {
    while (!over.load()) {
      SaveCopy c = s.saveCopy();
      if (c.kind == Kind::None || c.kind == Kind::Now) {
        if (c.problem != nullptr) {
          bad++;
        }
        std::this_thread::yield();
        continue;
      }
      if (c.problem == nullptr || (c.kind != Kind::Left && c.kind != Kind::SavePoint)) {
        bad++;
        continue;
      }
      const Problem& copy = *c.problem;
      taken++;
      bool keep = false;
      if (c.kind == Kind::SavePoint) {
        // a solve with its position and every assembly it counts
        if (copy.getSolveState() != ProblemState::Solving || copy.getAssemblerState().empty() ||
            copy.getNumberOfSavedSolutions() != copy.getNumAssemblies()) {
          bad++;
        }
        keep = !gotSolve.exchange(true);
      } else {
        // no solve, or one that had finished
        if (copy.getSolveState() == ProblemState::Solving ||
            (copy.getSolveState() == ProblemState::Unsolved &&
             copy.getNumberOfSavedSolutions() != 0)) {
          bad++;
        }
        keep = !(copy.getSolveState() == ProblemState::Solved ? gotEarlier : gotNone)
                    .exchange(true);
      }
      if (keep) {
        const std::lock_guard<std::mutex> lock(keptMutex);
        kept.push_back(std::move(c));
      }
    }
  });

  // Solves aborted a little way in: a copy then is the problem with
  // nothing, as before Solve and as the abort leaves it. (Any moment will
  // do, and the copier is to have been there.)
  for (unsigned int run = 0; run < 50 && (run < 4 || !gotNone.load()); run++) {
    REQUIRE(s.start().has_value());
    std::this_thread::sleep_for(std::chrono::milliseconds(run % 4));
    s.abort();
    REQUIRE(s.state() == SolveState::Idle);
  }
  // Then prepared and carried on, twice (the second Prepare drops a solve
  // that finished) and until the copier has taken a copy beside a search;
  // one taken here as the search begins too.
  unsigned int here = 0;
  for (unsigned int round = 0;
       round < 50 && (round < 2 || !gotEarlier.load() || !gotSolve.load()); round++) {
    REQUIRE(s.prepare().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    const std::string paused = told();
    prepared.insert(paused);
    REQUIRE(s.resume().has_value());
    const SaveCopy first = s.saveCopy();
    if (first.kind == Kind::SavePoint) {
      here++;
      REQUIRE(first.problem != nullptr);
      CHECK(timeless(ref, *first.problem) == paused);
      CHECK(first.saved == 0);
    }
    s.wait();
    REQUIRE(s.state() == SolveState::Finished);
    CHECK(totals(pr) == expected);
    lefts.insert(told());
  }
  over.store(true);
  copier.join();
  CHECK(bad.load() == 0);
  CHECK(taken.load() > 0);
  CHECK(here > 0);
  // one of each sort
  CHECK(kept.size() == 3);
  for (const SaveCopy& c : kept) {
    INFO("a copy of kind " << static_cast<int>(c.kind));
    const std::string text = timeless(ref, *c.problem);
    CHECK((c.kind == Kind::SavePoint ? prepared : lefts).contains(text));
    CHECK(carriedOn(ref, *c.problem, o) == expected);
  }
}

// ---- the sliding family -----------------------------------------------------------

// The starts a pause left waiting are searched with the assembler idle: a
// copy taken then is the solve as it stands, what a pause at that moment
// leaves (but for the time), with the start under search first among those
// that wait; and a Continue of the file ends as the straight solve.
TEST_CASE("save copy: a sliding run that searches its waiting starts gives the solve as it stands",
          "[solve][save][sliding][parallel]") {
  const SolveOptions o = slideSolve(1);
  const SlideTotals expected = straightSlide(manyStarts(), o, true);
  REQUIRE(expected.assemblies > 400);

  // the copy taken in the search of the first waiting start to go past its
  // second move, and of a late one
  for (const unsigned int target : {0U, 250U}) {
    INFO("the copy taken in search " << target << " or the first after it");
    Puzzle p = manyStarts();
    const Puzzle ref = p;
    Problem& pr = p.getProblem(0);
    SolveSession s(p, pr, o);
    SolveSessionTestAccess::saveChunk(s, 1);
    Watch watch(s);
    allStartsWaiting(s, watch);
    const std::size_t waiting = pr.getPending().size();
    REQUIRE(waiting > 300);
    const std::uint64_t counted = pr.getNumAssemblies();
    REQUIRE(counted + waiting == expected.assemblies);
    const std::uint64_t usedBefore = pr.getUsedMs();

    // the copy, then a pause, as that search ends its second move (the
    // search goes on meanwhile: the callback is its thread's)
    std::optional<SaveCopy> copy;
    std::uint64_t at = 0;
    unsigned int inSearch = 0;
    watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
      if (!copy && k >= target && depth >= 2) {
        copy = s.saveCopy();
        at = depth;
        inSearch = k;
        s.pause();
      }
    };
    REQUIRE(s.resume().has_value());
    s.wait();
    watch.onDepth = nullptr;
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(copy.has_value());
    REQUIRE(copy->kind == Kind::Move);
    REQUIRE(copy->problem != nullptr);
    const Problem& made = *copy->problem;
    CHECK(copy->move == at);
    CHECK(copy->why == SaveCopy::NoSavePoint::None);

    // what the pause right after it left, but for the time
    CHECK(timeless(ref, made) == timeless(ref, pr));
    CHECK(made.getUsedMs() >= usedBefore);
    CHECK(made.getUsedMs() <= pr.getUsedMs());
    // every start is counted or waits, the one under search among them
    CHECK(made.getSolveState() == ProblemState::Solving);
    CHECK_FALSE(made.getAssemblerState().empty());
    CHECK(made.getNumAssemblies() + made.getPending().size() == expected.assemblies);
    CHECK(made.getPending().size() == waiting - inSearch);
    CHECK(made.getNumAssemblies() == counted + inSearch);
    CHECK(copy->assemblies == made.getNumAssemblies());
    CHECK(copy->solutions == made.getNumSolutions());
    CHECK(copy->saved == made.getNumberOfSavedSolutions());
    CHECK(made.getSearchDepth() >= at);
    CHECK(made.getSlideLevelMs().size() == at);

    // the file carried on, and the paused solve itself
    CHECK(slidOn(ref, made, 1, true) == expected);
    solveToEnd(s);
    CHECK(slideTotals(pr, true) == expected);
  }
}

// With a work folder, through a solve: a fresh Solve searches its first
// starts with the assembler busy, and a copy is the problem as before
// Solve. After a pause the start it cut is searched with the assembler idle:
// the solve as it stands, at the move its saved search stands at, then at
// each move it ends; a file saved so and opened once the run is paused
// takes the saved search up at the move the file names. The starts found
// after it are searched with the assembler busy again: a copy is the solve
// as the last pause left it. Each of the files, carried on, ends as the
// straight solve.
TEST_CASE("save copy: a sliding run's copies while the assembler is busy and idle",
          "[solve][save][sliding][parallel]") {
  const ScratchDir scratch("savecopy_busy");
  // The straight solve, and the first of its searches after the fifth that
  // goes three moves deep or more: the one the case pauses and carries on.
  SlideTotals expected;
  unsigned int cut = 0;
  {
    Puzzle p = manyStarts();
    SolveSession s(p, p.getProblem(0), slideSolve(1, scratch.path() / "straight"));
    Watch watch(s);
    std::optional<unsigned int> found;
    watch.onDepth = [&found](unsigned int k, std::uint64_t depth) {
      if (!found && k >= 5 && depth >= 3) {
        found = k;
      }
    };
    REQUIRE(s.start().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Finished);
    expected = slideTotals(p.getProblem(0), true);
    REQUIRE(found.has_value());
    cut = *found;
  }

  const SolveOptions o = slideSolve(1, scratch.path() / "work");
  Puzzle p = manyStarts();
  const Puzzle ref = p;
  Problem& pr = p.getProblem(0);
  const std::string before = textOf(ref, pr);
  SolveSession s(p, pr, o);
  Watch watch(s);

  // The first run: a copy in that search as its first move ends, then a
  // pause there (its second move is cut: saved one move deep).
  std::optional<SaveCopy> busyFresh;
  watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
    if (!busyFresh && k == cut && depth == 1) {
      busyFresh = s.saveCopy();
      s.pause();
    }
  };
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(busyFresh.has_value());
  CHECK(busyFresh->kind == Kind::Left);
  REQUIRE(busyFresh->problem != nullptr);
  CHECK(textOf(ref, *busyFresh->problem) == before);
  const std::size_t waiting = pr.getPending().size();
  REQUIRE(waiting >= 1);
  const std::uint64_t counted = pr.getNumAssemblies();
  REQUIRE(counted == cut);

  // The second: the start that waits is searched with the assembler idle.
  // A copy as its search has taken its saved search up, one as its second
  // move ends, and a pause there.
  watch.searches.store(0);
  std::optional<SaveCopy> taken;
  std::optional<SaveCopy> idle;
  std::uint64_t takenAt = 0;
  watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
    if (k != 0) {
      return;
    }
    if (!taken) {
      taken = s.saveCopy();
      takenAt = depth;
    } else if (!idle && depth == 2) {
      idle = s.saveCopy();
      s.pause();
    }
  };
  REQUIRE(s.resume().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(taken.has_value());
  CHECK(taken->kind == Kind::Move);
  REQUIRE(taken->problem != nullptr);
  // the search stands where the first pause saved it
  CHECK(takenAt == 1);
  CHECK(taken->move == 1);
  CHECK(taken->problem->getPending().size() == waiting);
  CHECK(taken->problem->getNumAssemblies() == counted);
  REQUIRE(idle.has_value());
  CHECK(idle->kind == Kind::Move);
  REQUIRE(idle->problem != nullptr);
  CHECK(idle->move == 2);
  CHECK(timeless(ref, *idle->problem) == timeless(ref, pr));
  const std::string paused = textOf(ref, pr);

  // That file opened while the solve is paused, in its folder: its first
  // search takes the saved search up at the move the file names.
  {
    Puzzle q = opened(ref, *idle->problem);
    Problem& qr = q.getProblem(0);
    REQUIRE(qr.getSolveState() == ProblemState::Solving);
    SolveSession again(q, qr, o);
    Watch second(again);
    std::optional<std::uint64_t> first;
    second.onDepth = [&first](unsigned int k, std::uint64_t depth) {
      if (k == 0 && !first) {
        first = depth;
      }
    };
    solveToEnd(again);
    CHECK(slideTotals(qr, true) == expected);
    CHECK(first == 2);
  }

  // The third run, to the end (its start's saved search is gone meanwhile:
  // from the first move): a copy in a search of a start the assembler finds
  // is the solve as the pause before the run left it.
  watch.searches.store(0);
  std::optional<SaveCopy> busy;
  watch.onDepth = [&](unsigned int k, std::uint64_t /*depth*/) {
    if (k >= waiting + 3 && !busy) {
      busy = s.saveCopy();
    }
  };
  REQUIRE(s.resume().has_value());
  s.wait();
  watch.onDepth = nullptr;
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(slideTotals(pr, true) == expected);
  REQUIRE(busy.has_value());
  CHECK(busy->kind == Kind::SavePoint);
  REQUIRE(busy->problem != nullptr);
  CHECK(textOf(ref, *busy->problem) == paused);

  CHECK(slidOn(ref, *busyFresh->problem, 1, true) == expected);
  CHECK(slidOn(ref, *taken->problem, 1, true) == expected);
  CHECK(slidOn(ref, *busy->problem, 1, true) == expected);
}

// Copies taken again and again from another thread while a sliding run
// searches its waiting starts on several threads and goes on to the
// assembler's: in every one each start is counted or waits (never both,
// never neither: what a search came to is written in one hold of the
// lock), and those carried on end as the straight solve.
TEST_CASE("save copy: copies taken beside a sliding run", "[solve][save][sliding][parallel]") {
  // (several assembly threads: which of two starts with as many moves to
  // one picture is kept depends on the order they come in)
  const SolveOptions o = slideSolve(4);
  const SlideTotals expected = straightSlide(manyStarts(), o, false);

  Puzzle p = manyStarts();
  const Puzzle ref = p;
  Problem& pr = p.getProblem(0);
  SolveSession s(p, pr, o);
  SolveSessionTestAccess::saveChunk(s, 1);
  Watch watch(s);
  allStartsWaiting(s, watch);
  const std::uint64_t all = expected.assemblies;
  REQUIRE(pr.getNumAssemblies() + pr.getPending().size() == all);

  std::atomic<bool> over{false};
  std::mutex keptMutex;
  std::vector<std::shared_ptr<const Problem>> kept;
  std::atomic<unsigned int> moves{0};
  std::atomic<unsigned int> others{0};
  std::atomic<unsigned int> bad{0};
  std::thread copier([&] {
    while (!over.load()) {
      const SaveCopy c = s.saveCopy();
      if (c.kind == Kind::None || c.kind == Kind::Now) {
        std::this_thread::yield();
        continue;
      }
      if (c.problem == nullptr || c.kind == Kind::Left || c.kind == Kind::BeforeRun) {
        // (the run carries a paused solve on: never without it)
        bad++;
        continue;
      }
      const Problem& copy = *c.problem;
      if (copy.getSolveState() != ProblemState::Solving || copy.getAssemblerState().empty() ||
          copy.getNumAssemblies() + copy.getPending().size() != all ||
          copy.getNumberOfSavedSolutions() != copy.getNumSolutions()) {
        bad++;
      }
      const unsigned int n = c.kind == Kind::Move ? moves.fetch_add(1) : others.fetch_add(1);
      if (c.kind == Kind::Move && n % 8 == 0) {
        const std::lock_guard<std::mutex> lock(keptMutex);
        if (kept.size() < 3) {
          kept.push_back(c.problem);
        }
      }
    }
  });
  REQUIRE(s.resume().has_value());
  s.wait();
  over.store(true);
  copier.join();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(bad.load() == 0);
  CHECK(moves.load() > 0);
  CHECK(slideTotals(pr, false) == expected);
  for (const std::shared_ptr<const Problem>& copy : kept) {
    CHECK(slidOn(ref, *copy, 4, false) == expected);
  }
}

// A save asked of the search under way (saveSoon): its folder holds the
// search at the end of the move under way, with no stop, where the
// autosave would not have come for a minute.
TEST_CASE("save copy: a search asked to save does so at the end of its move and goes on",
          "[solve][save][sliding][parallel]") {
  const ScratchDir scratch("savecopy_soon");
  const test::GridBoard board = test::settledHeartBoard(1);
  const auto solve = [](const std::filesystem::path& dir) {
    SolveOptions o;
    o.disassemble = true;
    o.reduce = false;
    o.threads = 2;
    o.solutionLimit = 0;
    o.sliding.nested = true;
    o.sliding.workDir = dir.string();
    return o;
  };
  // (what the run that is asked finds is what the one that is not finds)
  std::optional<SlideTotals> found;

  // asked as move 5 ends (the level's end is still to come: the save is
  // made there); looked for as each later move ends
  constexpr std::uint64_t kAsk = 5;
  for (const bool asks : {true, false}) {
    INFO((asks ? "asked" : "not asked"));
    const std::filesystem::path dir = scratch.path() / (asks ? "asked" : "not");
    Puzzle p = board.puz;
    Problem& pr = p.getProblem(0);
    SolveSession s(p, pr, solve(dir));
    Watch watch(s);
    // (no autosave of its own in this run, however slow the machine: the
    // first is a minute in)
    watch.setUp = [](sliding::SlideSearch& search) { search.autosaveFloorSeconds = 3600; };
    std::optional<unsigned int> beforeAsk;
    std::optional<unsigned int> oneLater;
    std::optional<unsigned int> twoLater;
    std::atomic<bool> seen{false};
    watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
      if (k != 0) {
        return;
      }
      if (depth == kAsk) {
        beforeAsk = savedDepth(dir);
        if (asks) {
          s.saveSoon();
        }
        seen.store(true);
      } else if (depth == kAsk + 1) {
        oneLater = savedDepth(dir);
      } else if (depth == kAsk + 2) {
        twoLater = savedDepth(dir);
      }
    };
    REQUIRE(s.start().has_value());
    s.wait();
    watch.onDepth = nullptr;
    // the search never stopped
    REQUIRE(s.state() == SolveState::Finished);
    const SlideTotals ended = slideTotals(pr, true);
    CHECK(ended.solutions == 1);
    if (found) {
      CHECK(ended == *found);
    }
    found = ended;
    REQUIRE(seen.load());
    // nothing saved by itself
    CHECK_FALSE(beforeAsk.has_value());
    if (asks) {
      // saved at the end of the move it was asked in, once
      CHECK(oneLater == kAsk);
      CHECK(twoLater == kAsk);
    } else {
      CHECK_FALSE(oneLater.has_value());
      CHECK_FALSE(twoLater.has_value());
    }
  }
}

// ---- the stacking family ----------------------------------------------------------

// A stacking run: a file saved meanwhile holds the problem as before the
// run (the search is its folder's), from the first moment of the run to
// its last, copies taken again and again from another thread.
TEST_CASE("save copy: a stacking run gives the problem as before the run",
          "[solve][save][stacking][parallel]") {
  const ScratchDir scratch("savecopy_stacking");
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  o.stacking.workDir = (scratch.path() / "work").string();

  // the moves of the shortest path, from a solve never paused
  unsigned int moves = 0;
  {
    SolveOptions plain = o;
    plain.stacking.workDir = (scratch.path() / "straight").string();
    Puzzle q = panexSwap(4);
    SolveSession straightOne(q, q.getProblem(0), plain);
    REQUIRE(straightOne.start().has_value());
    straightOne.wait();
    REQUIRE(straightOne.state() == SolveState::Finished);
    REQUIRE(q.getProblem(0).getNumberOfSavedSolutions() == 1);
    moves = stacking::logicalMoves(*q.getProblem(0).getSavedSolution(0).getDisassembly());
    REQUIRE(moves > 60);
  }

  Puzzle p = panexSwap(4);
  const Puzzle ref = p;
  Problem& pr = p.getProblem(0);
  SolveSession s(p, pr, o);
  std::uint64_t pauseAt = 20;

  // each run's copies against the problem as the run found it
  const auto runBeside = [&](const std::function<Result<void>()>& launch, bool pauses) {
    const std::string before = textOf(ref, pr);
    std::atomic<bool> over{false};
    std::atomic<unsigned int> taken{0};
    std::atomic<unsigned int> bad{0};
    std::shared_ptr<const Problem> last;
    REQUIRE(launch().has_value());
    std::thread copier([&] {
      while (!over.load()) {
        const SaveCopy c = s.saveCopy();
        if (c.kind == Kind::None) {
          std::this_thread::yield();
          continue;
        }
        if (c.kind != Kind::BeforeRun || c.problem == nullptr ||
            textOf(ref, *c.problem) != before) {
          bad++;
        }
        last = c.problem;
        taken++;
      }
    });
    if (pauses) {
      while (isActive(s.state()) && s.progress().searchDepth < pauseAt) {
        std::this_thread::sleep_for(std::chrono::microseconds(200));
      }
      s.pause();
    }
    s.wait();
    over.store(true);
    copier.join();
    CHECK(bad.load() == 0);
    CHECK(taken.load() > 0);
    return last;
  };

  // Solve, paused part way: the problem as it was, unsolved
  std::shared_ptr<const Problem> first = runBeside([&] { return s.start(); }, true);
  if (s.state() == SolveState::Finished) {
    SKIP("the search was through before it was paused");
  }
  REQUIRE(s.state() == SolveState::Paused);
  REQUIRE(first != nullptr);
  CHECK(first->getSolveState() == ProblemState::Unsolved);
  CHECK(s.saveCopy().kind == Kind::None);
  CHECK_FALSE(panex::savedSearch(p, pr, o.stacking.workDir).empty());

  // Continue, paused again: the problem as the first pause left it
  pauseAt = 40;
  std::shared_ptr<const Problem> second = runBeside([&] { return s.resume(); }, true);
  if (s.state() == SolveState::Finished) {
    SKIP("the search was through before it was paused again");
  }
  REQUIRE(second != nullptr);
  CHECK(second->getSolveState() == ProblemState::Solved);
  CHECK(second->getNumberOfSavedSolutions() == 0);

  // that file opened: the saved search is carried on from its folder
  {
    Puzzle q = opened(ref, *second);
    Problem& qr = q.getProblem(0);
    REQUIRE_FALSE(panex::savedSearch(q, qr, o.stacking.workDir).empty());
    SolveSession again(q, qr, o);
    REQUIRE(again.resume().has_value());
    again.wait();
    REQUIRE(again.state() == SolveState::Finished);
    REQUIRE(qr.getNumberOfSavedSolutions() == 1);
    CHECK(stacking::logicalMoves(*qr.getSavedSolution(0).getDisassembly()) == moves);
  }
  // and the solve itself to its end (its saved search is gone: from the
  // start), a copy still the problem as that run found it
  (void)runBeside([&] { return s.resume(); }, false);
  REQUIRE(s.state() == SolveState::Finished);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  CHECK(stacking::logicalMoves(*pr.getSavedSolution(0).getDisassembly()) == moves);
}
