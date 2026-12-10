// SPDX-License-Identifier: GPL-3.0-or-later
// The save copy of a solve session (SolveSession::saveCopy): a running
// problem as a file holds it, taken while the run goes on, for each family
// of solve; that a copy is a file state a later Continue carries on to the
// straight solve's results; and the save a sliding search makes at the end
// of its level when asked (SolveSession::saveSoon). New cases
// (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, steps 4.1 and 4.4): the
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

// Find Solutions of a board of blocks with nested slides (test::GridBoard,
// one start): its search kept in `dir`, or in memory alone with none.
SolveOptions boardSolve(const std::filesystem::path& dir = {}) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  o.solutionLimit = 0;
  o.sliding.nested = true;
  o.sliding.workDir = dir.string();
  return o;
}

// What a finished sliding solve of one start found, to the letter: the
// counts and endings, each solution's levels and moves text, and the
// solutions as a file holds them (the start and every state of the path).
struct SlideAnswer {
  SlideTotals totals;
  std::multiset<std::string> moves;
  std::string paths;
  bool operator==(const SlideAnswer&) const = default;
};

SlideAnswer slideAnswer(const Puzzle& in, const Problem& pr) {
  SlideAnswer a;
  a.totals = slideTotals(pr, true);
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    const Disassembly* d = pr.getSavedSolution(i).getDisassemblyInfo();
    REQUIRE(d != nullptr);
    a.moves.insert(std::to_string(d->sumMoves()) + " moves, levels " + d->movesText());
  }
  const std::string text = textOf(in, pr);
  const std::size_t from = text.find("<solutions>");
  const std::size_t to = text.find("</solutions>");
  REQUIRE(from != std::string::npos);
  REQUIRE(to != std::string::npos);
  a.paths = text.substr(from, to - from);
  return a;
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
    // why it is of no save point: from the run's estimate (no save point
    // was asked for, so none overran)
    if (c.why == SaveCopy::NoSavePoint::Preparing) {
      preparing++;
    } else {
      CHECK(c.why != SaveCopy::NoSavePoint::Overran);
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
        // (carried on: it does not prepare, and no save point was asked for)
        CHECK(copy.why != SaveCopy::NoSavePoint::Preparing);
        CHECK(copy.why != SaveCopy::NoSavePoint::Overran);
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

// With a work folder, through a solve: every start is searched with the
// assembler stopped, so a copy is the solve as it stands in a fresh Solve's
// searches too (step 4.2: it was the problem as before Solve there, the
// start being searched inside the assembler's callback). After a pause the
// start it cut is searched first: the solve as it stands, at the move its
// saved search stands at, then at each move it ends; a file saved so and
// opened once the run is paused takes the saved search up at the move the
// file names. A copy in the search of a start the assembler finds after it
// is the solve as it stands again. Each of the files, carried on, ends as
// the straight solve.
TEST_CASE("save copy: a sliding run's copies through a solve with a work folder",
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
  SolveSession s(p, pr, o);
  Watch watch(s);

  // The first run: a copy in that search as its first move ends, then a
  // pause there (its second move is cut: saved one move deep).
  std::optional<SaveCopy> fresh;
  watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
    if (!fresh && k == cut && depth == 1) {
      fresh = s.saveCopy();
      s.pause();
    }
  };
  REQUIRE(s.start().has_value());
  s.wait();
  REQUIRE(s.state() == SolveState::Paused);
  const std::size_t waiting = pr.getPending().size();
  REQUIRE(waiting == 1);
  const std::uint64_t counted = pr.getNumAssemblies();
  REQUIRE(counted == cut);
  // the solve as it stood: the starts before it counted, its own start the
  // one that waits, the assembler's position; what the pause left
  REQUIRE(fresh.has_value());
  CHECK(fresh->kind == Kind::Move);
  REQUIRE(fresh->problem != nullptr);
  CHECK(fresh->move == 1);
  CHECK(fresh->problem->getSolveState() == ProblemState::Solving);
  CHECK_FALSE(fresh->problem->getAssemblerState().empty());
  CHECK(fresh->problem->getPending().size() == 1);
  CHECK(fresh->problem->getNumAssemblies() == counted);
  CHECK(timeless(ref, *fresh->problem) == timeless(ref, pr));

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
  // is the solve as it stands then, that start the one that waits and
  // those the run searched before it counted.
  watch.searches.store(0);
  std::optional<SaveCopy> later;
  unsigned int laterIn = 0;
  watch.onDepth = [&](unsigned int k, std::uint64_t /*depth*/) {
    if (k >= waiting + 3 && !later) {
      later = s.saveCopy();
      laterIn = k;
    }
  };
  REQUIRE(s.resume().has_value());
  s.wait();
  watch.onDepth = nullptr;
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(slideTotals(pr, true) == expected);
  REQUIRE(later.has_value());
  CHECK(later->kind == Kind::Move);
  REQUIRE(later->problem != nullptr);
  CHECK(later->problem->getSolveState() == ProblemState::Solving);
  CHECK(later->problem->getPending().size() == 1);
  CHECK(later->problem->getNumAssemblies() == counted + laterIn);
  CHECK(textOf(ref, *later->problem) != paused);

  CHECK(slidOn(ref, *fresh->problem, 1, true) == expected);
  CHECK(slidOn(ref, *taken->problem, 1, true) == expected);
  CHECK(slidOn(ref, *later->problem, 1, true) == expected);
}

// The first start of a fresh Solve (step 4.2), the usual long search of one
// start: it is searched with the assembler stopped right after it, so a
// copy taken in its search is the solve as it stands, with the assembler's
// position and the start as the one that waits: what a pause at that
// moment leaves. (The start was searched inside the assembler's callback,
// and the copy was the problem as before Solve.) Written into a file and
// opened once the run is paused, it is carried on from the move it names to
// the straight solve's answer. A pause at the end of the move and a save
// point in that search end the run as they did: paused, the start back with
// the waiting ones, the assembler's position kept; Continue takes the saved
// search up there, to the same answer.
TEST_CASE("save copy: the first start of a fresh Solve is saved as it stands",
          "[solve][save][sliding][parallel]") {
  const ScratchDir scratch("savecopy_first");
  const test::GridBoard board = test::settledHeartBoard(1);
  SlideAnswer expected;
  {
    Puzzle p = board.puz;
    SolveSession s(p, p.getProblem(0), boardSolve());
    REQUIRE(s.start().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Finished);
    expected = slideAnswer(board.puz, p.getProblem(0));
    REQUIRE(expected.totals.assemblies == 1);
    REQUIRE(expected.totals.solutions == 1);
  }
  // a solve of `copy` from a file, in `dir` or in memory, to its end; the
  // depth its first search tells first
  const auto carried = [&](const Problem& copy, const std::filesystem::path& dir,
                           std::optional<std::uint64_t>* first) {
    Puzzle q = opened(board.puz, copy);
    Problem& qr = q.getProblem(0);
    REQUIRE(qr.getSolveState() == ProblemState::Solving);
    SolveSession again(q, qr, boardSolve(dir));
    Watch second(again);
    second.onDepth = [first](unsigned int k, std::uint64_t depth) {
      if (first != nullptr && k == 0 && !first->has_value()) {
        *first = depth;
      }
    };
    solveToEnd(again);
    return slideAnswer(board.puz, qr);
  };
  // the paused solve itself carried on to its end (Continue); the depth its
  // first search tells first
  const auto continued = [](SolveSession& s, Watch& watch) {
    std::optional<std::uint64_t> first;
    watch.searches.store(0);
    watch.onDepth = [&first](unsigned int k, std::uint64_t depth) {
      if (k == 0 && !first) {
        first = depth;
      }
    };
    solveToEnd(s);
    watch.onDepth = nullptr;
    return first;
  };
  constexpr std::uint64_t kAt = 5;

  SECTION("a copy, then a pause") {
    const std::filesystem::path dir = scratch.path() / "pause";
    Puzzle p = board.puz;
    const Puzzle ref = p;
    Problem& pr = p.getProblem(0);
    SolveSession s(p, pr, boardSolve(dir));
    Watch watch(s);
    // a copy as the search tells its first depth, and one as move 5 ends,
    // with a pause there (move 6 is cut: saved five moves deep)
    std::optional<SaveCopy> first;
    std::uint64_t firstAt = 0;
    std::optional<SaveCopy> copy;
    watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
      if (k != 0) {
        return;
      }
      if (!first) {
        first = s.saveCopy();
        firstAt = depth;
      }
      if (!copy && depth == kAt) {
        copy = s.saveCopy();
        s.pause();
      }
    };
    REQUIRE(s.start().has_value());
    s.wait();
    watch.onDepth = nullptr;
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(pr.getPending().size() == 1);

    REQUIRE(first.has_value());
    CHECK(first->kind == Kind::Move);
    REQUIRE(first->problem != nullptr);
    CHECK(first->move == firstAt);
    CHECK(first->problem->getPending().size() == 1);

    REQUIRE(copy.has_value());
    REQUIRE(copy->kind == Kind::Move);
    REQUIRE(copy->problem != nullptr);
    const Problem& made = *copy->problem;
    CHECK(copy->move == kAt);
    CHECK(copy->why == SaveCopy::NoSavePoint::None);
    CHECK(copy->assemblies == 0);
    CHECK(copy->solutions == 0);
    CHECK(copy->saved == 0);
    // the position, and the start under search the one that waits
    CHECK(made.getSolveState() == ProblemState::Solving);
    CHECK_FALSE(made.getAssemblerState().empty());
    REQUIRE(made.getPending().size() == 1);
    CHECK_FALSE(made.getPending()[0].counted);
    CHECK(test::fingerprint(made.getPending()[0].assembly) ==
          test::fingerprint(pr.getPending()[0].assembly));
    CHECK(made.getNumAssemblies() == 0);
    CHECK(made.getSearchDepth() == kAt);
    CHECK(made.getSlideLevelMs().size() == kAt);
    // what the pause right after it left, but for the time
    CHECK(timeless(ref, made) == timeless(ref, pr));
    CHECK(made.getAssemblerState() == pr.getAssemblerState());
    CHECK(savedDepth(dir) == kAt);

    // the file opened while the solve is paused, in its folder: the saved
    // search is taken up at the move the file names
    std::optional<std::uint64_t> took;
    CHECK(carried(made, dir, &took) == expected);
    CHECK(took == kAt);
  }

  SECTION("a pause at the end of the move") {
    const std::filesystem::path dir = scratch.path() / "levelend";
    Puzzle p = board.puz;
    const Puzzle ref = p;
    Problem& pr = p.getProblem(0);
    SolveSession s(p, pr, boardSolve(dir));
    Watch watch(s);
    // a copy as move 4 ends, and the wish: the search takes it right there
    // and stops, saved four moves deep
    bool asked = false;
    std::optional<SaveCopy> copy;
    watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
      if (k == 0 && !copy && depth == kAt - 1) {
        copy = s.saveCopy();
        asked = s.pauseAtLevelEnd(true).has_value();
      }
    };
    REQUIRE(s.start().has_value());
    s.wait();
    watch.onDepth = nullptr;
    REQUIRE(asked);
    REQUIRE(s.state() == SolveState::Paused);
    CHECK(s.progress().pausedAtLevelEnd);
    CHECK_FALSE(s.progress().atSavePoint);
    // the start back with the waiting ones, not counted; the position kept
    REQUIRE(pr.getPending().size() == 1);
    CHECK_FALSE(pr.getPending()[0].counted);
    CHECK(pr.getNumAssemblies() == 0);
    CHECK_FALSE(pr.getAssemblerState().empty());
    CHECK(savedDepth(dir) == kAt - 1);
    REQUIRE(copy.has_value());
    REQUIRE(copy->kind == Kind::Move);
    REQUIRE(copy->problem != nullptr);
    CHECK(copy->move == kAt - 1);
    CHECK(timeless(ref, *copy->problem) == timeless(ref, pr));
    // (paused for the user: the problem is its own copy)
    CHECK(s.saveCopy().kind == Kind::None);

    // Continue takes the saved search up where the pause left it
    CHECK(continued(s, watch) == kAt - 1);
    CHECK(slideAnswer(ref, pr) == expected);
  }

  SECTION("a save point") {
    const std::filesystem::path dir = scratch.path() / "savepoint";
    Puzzle p = board.puz;
    const Puzzle ref = p;
    Problem& pr = p.getProblem(0);
    SolveSession s(p, pr, boardSolve(dir));
    Watch watch(s);
    // asked for as move 4 ends: the search stops there, saved
    watch.onDepth = [&](unsigned int k, std::uint64_t depth) {
      if (k == 0 && depth == kAt - 1) {
        s.pauseAtSavePoint();
      }
    };
    REQUIRE(s.start().has_value());
    s.wait();
    watch.onDepth = nullptr;
    REQUIRE(s.state() == SolveState::Paused);
    CHECK(s.progress().atSavePoint);
    REQUIRE(pr.getPending().size() == 1);
    CHECK_FALSE(pr.getPending()[0].counted);
    CHECK(pr.getNumAssemblies() == 0);
    CHECK_FALSE(pr.getAssemblerState().empty());
    CHECK(savedDepth(dir) == kAt - 1);
    // the solve as it stands now, the problem itself
    const SaveCopy now = s.saveCopy();
    CHECK(now.kind == Kind::Now);
    CHECK(now.problem == nullptr);

    CHECK(continued(s, watch) == kAt - 1);
    CHECK(slideAnswer(ref, pr) == expected);
  }
}

// Many starts, from a fresh Solve (step 4.2): the assembly search stops at
// each start it finds, the run searches the start, and the search goes on
// past it. A copy taken while a start is searched has that start as the one
// that waits, the starts before it counted and the assembler past it. One
// taken between two starts, the assembly search stopped at a start the run
// has not taken in yet, is the solve at the position before that start,
// without it: carried on, the search finds it again. So no start is lost or
// searched twice: each of the files ends as the straight solve, start for
// start. The assembly search runs as the plain one, whose stopped position
// stays small however many starts it has handed over.
TEST_CASE("save copy: a fresh Solve of many starts saves each start once",
          "[solve][save][sliding][parallel]") {
  for (const unsigned int threads : {1U, 4U}) {
    INFO(threads << " threads");
    // (several assembly threads: which of two starts with as many moves to
    // one picture is kept depends on the order they come in)
    const bool one = threads == 1;
    const SolveOptions o = slideSolve(threads);
    const SlideTotals expected = straightSlide(manyStarts(), o, one);
    REQUIRE(expected.assemblies > 400);

    Puzzle p = manyStarts();
    const Puzzle ref = p;
    Problem& pr = p.getProblem(0);
    const std::string before = textOf(ref, pr);
    SolveSession s(p, pr, o);
    SolveSessionTestAccess::saveChunk(s, 1);
    Watch watch(s);
    struct Taken {
      unsigned int at;
      SaveCopy copy;
    };
    // as the assembly search has stopped at its n-th start (from 0), and in
    // the k-th search (both on the run's thread)
    std::vector<Taken> between;
    std::vector<Taken> during;
    unsigned int found = 0;
    SolveSessionTestAccess::onFound(s, [&] {
      const unsigned int n = found++;
      if (n == 0 || n == 1 || n == 200) {
        between.push_back(Taken{n, s.saveCopy()});
      }
    });
    watch.onDepth = [&](unsigned int k, std::uint64_t /*depth*/) {
      if ((k == 0 || k == 200) && (during.empty() || during.back().at != k)) {
        during.push_back(Taken{k, s.saveCopy()});
      }
    };
    REQUIRE(s.start().has_value());
    s.wait();
    watch.onDepth = nullptr;
    REQUIRE(s.state() == SolveState::Finished);
    CHECK(slideTotals(pr, one) == expected);
    // the assembly search stopped once for each start
    CHECK(found == expected.assemblies);
    REQUIRE(between.size() == 3);
    REQUIRE(during.size() == 2);

    for (const Taken& t : between) {
      INFO("between two starts, the assembly search stopped at start " << t.at);
      REQUIRE(t.copy.problem != nullptr);
      const Problem& made = *t.copy.problem;
      if (t.at == 0) {
        // no start taken in yet: the problem as before Solve
        CHECK(t.copy.kind == Kind::Left);
        CHECK(textOf(ref, made) == before);
        continue;
      }
      {
        REQUIRE(t.copy.kind == Kind::Move);
        CHECK_FALSE(t.copy.move.has_value());
        CHECK(made.getSolveState() == ProblemState::Solving);
        CHECK_FALSE(made.getAssemblerState().empty());
        // the start just found is not the copy's yet; those before it are
        // counted
        CHECK(made.getPending().empty());
        CHECK(made.getNumAssemblies() == t.at);
        CHECK(made.getNumberOfSavedSolutions() == made.getNumSolutions());
      }
      CHECK(slidOn(ref, made, threads, one) == expected);
    }
    // The assembly search stops at every start as the plain search, whose
    // position is its stack of rows: it does not grow with the starts found
    // (a split or vector search stopped there is left as the branches it
    // had not tried, more with every stop).
    CHECK(between[2].copy.problem->getAssemblerState().size() <
          2 * between[1].copy.problem->getAssemblerState().size());
    for (const Taken& t : during) {
      INFO("in search " << t.at);
      REQUIRE(t.copy.kind == Kind::Move);
      REQUIRE(t.copy.problem != nullptr);
      const Problem& made = *t.copy.problem;
      CHECK(made.getSolveState() == ProblemState::Solving);
      CHECK_FALSE(made.getAssemblerState().empty());
      CHECK(made.getPending().size() == 1);
      CHECK(made.getNumAssemblies() == t.at);
      CHECK(made.getNumberOfSavedSolutions() == made.getNumSolutions());
      CHECK(slidOn(ref, made, threads, one) == expected);
    }
  }
}

// Copies taken again and again from another thread through a fresh Solve of
// many starts on several threads: the problem as before Solve until the
// first start is taken in, then the solve as it stands, through every
// search and every stop and carrying on of the assembly search between
// them; never the solve without its position. Those carried on end as the
// straight solve.
TEST_CASE("save copy: copies taken beside a fresh sliding Solve",
          "[solve][save][sliding][parallel]") {
  const SolveOptions o = slideSolve(4);
  const SlideTotals expected = straightSlide(manyStarts(), o, false);

  Puzzle p = manyStarts();
  const Puzzle ref = p;
  Problem& pr = p.getProblem(0);
  const std::string before = textOf(ref, pr);
  SolveSession s(p, pr, o);
  SolveSessionTestAccess::saveChunk(s, 1);

  std::atomic<bool> over{false};
  std::mutex keptMutex;
  std::vector<std::shared_ptr<const Problem>> kept;
  std::shared_ptr<const Problem> last;
  std::atomic<unsigned int> moves{0};
  std::atomic<unsigned int> bad{0};
  std::thread copier([&] {
    while (!over.load()) {
      const SaveCopy c = s.saveCopy();
      if (c.kind == Kind::None || c.kind == Kind::Now) {
        std::this_thread::yield();
        continue;
      }
      if (c.problem == nullptr || c.kind == Kind::SavePoint || c.kind == Kind::BeforeRun) {
        bad++;
        continue;
      }
      const Problem& copy = *c.problem;
      if (c.kind == Kind::Left) {
        // before the first start, and once the solve has finished
        if (textOf(ref, copy) != before) {
          bad++;
        }
        continue;
      }
      if (copy.getSolveState() != ProblemState::Solving || copy.getAssemblerState().empty() ||
          copy.getPending().size() > 1 ||
          copy.getNumberOfSavedSolutions() != copy.getNumSolutions()) {
        bad++;
      }
      const unsigned int n = moves.fetch_add(1);
      const std::lock_guard<std::mutex> lock(keptMutex);
      if (n % 16 == 0 && kept.size() < 2) {
        kept.push_back(c.problem);
      }
      last = c.problem;
    }
  });
  REQUIRE(s.start().has_value());
  s.wait();
  over.store(true);
  copier.join();
  REQUIRE(s.state() == SolveState::Finished);
  CHECK(bad.load() == 0);
  CHECK(moves.load() > 0);
  CHECK(slideTotals(pr, false) == expected);
  if (last) {
    kept.push_back(last);
  }
  for (const std::shared_ptr<const Problem>& copy : kept) {
    CHECK(slidOn(ref, *copy, 4, false) == expected);
  }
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

// ---- the save point's estimate ---------------------------------------------------

// Why a copy of an assembly run is of no save point taken for the save
// (SaveCopy::why), from the run's state and the estimate of how long one
// would take (SolveProgress::savePointMs's number). New (step 4.8).
TEST_CASE("save point estimate: why a copy has no save point", "[solve][save]") {
  using Why = SaveCopy::NoSavePoint;
  CHECK(noSavePointWhy(true, false, std::nullopt) == Why::Preparing);
  CHECK(noSavePointWhy(true, true, 0) == Why::Preparing);
  CHECK(noSavePointWhy(false, true, std::nullopt) == Why::Overran);
  CHECK(noSavePointWhy(false, true, 10) == Why::Overran);
  CHECK(noSavePointWhy(false, false, std::nullopt) == Why::Unknown);
  CHECK(noSavePointWhy(false, false, 0) == Why::None);
  CHECK(noSavePointWhy(false, false, kBriefSavePointMs - 1) == Why::None);
  CHECK(noSavePointWhy(false, false, kBriefSavePointMs) == Why::Long);
  CHECK(noSavePointWhy(false, false, 10 * kBriefSavePointMs) == Why::Long);
}

// An assembly run tells how long a save point would take (savePointMs):
// none while it prepares, once it is stopping and with no run; known once
// five take-aparts have finished in the solve. A copy of the run says why
// it is of no save point from that same number, and Overran where one was
// asked for and is not reached yet; at the save point the copy is the
// solve as it stands, with nothing to say. New (step 4.8).
TEST_CASE("save point estimate: an assembly run's progress, and a copy's why from it",
          "[solve][save][parallel]") {
  using Why = SaveCopy::NoSavePoint;
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  Puzzle p = fresh("SolidSixPieceBurrs.xmpuzzle");
  SolveSession s(p, p.getProblem(0), o);

  // progress and copies read all the while (ThreadSanitizer)
  // (the save points asked for, and the runs they stopped that have ended:
  // a copy that says Overran comes between the two of one of them)
  std::atomic<bool> over{false};
  std::atomic<unsigned int> asks{0};
  std::atomic<unsigned int> ended{0};
  std::atomic<unsigned int> bad{0};
  std::atomic<unsigned int> known{0};
  std::thread watcher([&] {
    while (!over.load()) {
      const unsigned int endedBefore = ended.load();
      const SolveProgress g = s.progress();
      if (g.savePointMs &&
          (!isActive(g.state) || g.state == SolveState::Preparing ||
           g.stage == SolveStage::Stopping)) {
        bad++;
      }
      if (g.savePointMs) {
        known++;
      }
      const SaveCopy c = s.saveCopy();
      const bool ofRun = c.kind == Kind::Left || c.kind == Kind::SavePoint;
      if ((!ofRun && c.why != Why::None) || (c.why == Why::Overran && asks.load() <= endedBefore)) {
        bad++;
      }
      std::this_thread::yield();
    }
  });

  // the take-aparts the solve has finished: its earlier runs' and the run's
  const auto finishedInSolve = [&s]() -> std::uint64_t {
    const auto t = SolveSessionTestAccess::takeApartTimes(s);
    return SolveSessionTestAccess::earlierTakeAparts(s).first +
           (t && t->second ? t->first.finished : 0);
  };
  // until an estimate is told from five take-aparts or more (before that it
  // is told only while none is under way or waiting: 0), then a save point
  // asked for
  const auto toSavePoint = [&]() -> bool {
    std::optional<std::uint64_t> told;
    while (isActive(s.state()) &&
           !((told = s.progress().savePointMs) && finishedInSolve() >= kTimedTakeAparts)) {
      std::this_thread::yield();
    }
    if (!told) {
      s.wait();
      return false;
    }
    // known so, it stays known until the run stops: a copy says why from it
    // (the first copy may come as the run ends: then it has nothing to say)
    const SaveCopy before = s.saveCopy();
    if (before.kind == Kind::Left || before.kind == Kind::SavePoint) {
      CHECK((before.why == Why::None || before.why == Why::Long));
    }
    asks++;
    s.pauseAtSavePoint();
    const SaveCopy waiting = s.saveCopy();
    const bool overran = waiting.kind == Kind::Left || waiting.kind == Kind::SavePoint;
    if (overran) {
      CHECK(waiting.why == Why::Overran);
    }
    s.wait();
    ended++;
    if (s.state() == SolveState::Paused) {
      const SolveProgress g = s.progress();
      CHECK(g.atSavePoint);
      CHECK_FALSE(g.savePointMs.has_value());
      const SaveCopy at = s.saveCopy();
      CHECK(at.kind == Kind::Now);
      CHECK(at.why == Why::None);
    }
    return overran;
  };

  REQUIRE(s.start().has_value());
  unsigned int overran = toSavePoint() ? 1 : 0;
  unsigned int rounds = 1;
  while (s.state() == SolveState::Paused && rounds < 20) {
    REQUIRE(s.resume().has_value());
    // carried on: neither preparing nor asked for a save point yet
    const SaveCopy first = s.saveCopy();
    if (first.kind == Kind::SavePoint) {
      CHECK(first.why != Why::Preparing);
      CHECK(first.why != Why::Overran);
    }
    overran += toSavePoint() ? 1 : 0;
    rounds++;
  }
  solveToEnd(s);
  over.store(true);
  watcher.join();
  CHECK(bad.load() == 0);
  CHECK(known.load() > 0);
  INFO(rounds << " save points, " << overran << " copies taken before one was reached");
  CHECK(overran > 0);
  CHECK_FALSE(s.progress().savePointMs.has_value());
}

// The mean the estimate goes by is the solve's: a run carried on after a
// save point (a Save's, the journal's) knows it from its first take-apart,
// with the take-aparts of the runs before it, not only once five more have
// finished; Solve begins the solve again and forgets it. Without that,
// each carry-on began the count again, and a run that takes few apart was
// "not known" each time (Audit S, finding 1).
TEST_CASE("save point estimate: a Continue keeps the solve's take-aparts' mean, Solve forgets it",
          "[solve][save][parallel]") {
  using Access = SolveSessionTestAccess;
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  Puzzle p = fresh("SolidSixPieceBurrs.xmpuzzle");
  SolveSession s(p, p.getProblem(0), o);

  // until five or more have finished in the run, then to a save point
  const auto toSavePoint = [&] {
    for (;;) {
      const auto t = Access::takeApartTimes(s);
      if (!isActive(s.state()) ||
          (t && t->second && t->first.finished >= kTimedTakeAparts)) {
        break;
      }
      std::this_thread::yield();
    }
    s.pauseAtSavePoint();
    s.wait();
    return s.state() == SolveState::Paused;
  };
  // the run's own take-aparts, once they are there (none if it ends first)
  const auto runsOwn = [&]() -> std::optional<TakeApartTimes> {
    for (;;) {
      if (const auto t = Access::takeApartTimes(s); t && t->second) {
        return t->first;
      }
      if (!isActive(s.state())) {
        return std::nullopt;
      }
      std::this_thread::yield();
    }
  };
  // While the run's own take-aparts are there and it assembles or takes
  // apart, its estimate is told: the earlier runs' five or more count, also
  // before five of its own have finished with one under way or waiting
  // (`early`: such reads; without the earlier runs' times, not known then).
  // Read until five of its own have finished.
  const auto toldThrough = [&] {
    unsigned int early = 0;
    for (;;) {
      const auto t = Access::takeApartTimes(s);
      const SolveProgress g = s.progress();
      if (!isActive(g.state) || (t && t->second && t->first.finished >= kTimedTakeAparts)) {
        return early;
      }
      if (t && t->second && (g.state == SolveState::Assembling || g.state == SolveState::Draining) &&
          g.stage != SolveStage::Stopping) {
        CHECK(g.savePointMs.has_value());
        if (!t->first.runningMs.empty() || t->first.waiting != 0) {
          early++;
        }
      }
      std::this_thread::yield();
    }
  };

  REQUIRE(s.start().has_value());
  REQUIRE(toSavePoint());
  using Times = std::pair<std::uint64_t, std::uint64_t>;
  CHECK(Access::earlierTakeAparts(s) == Times{0, 0});
  const auto first = Access::takeApartTimes(s);
  REQUIRE(first.has_value());
  REQUIRE(first->first.finished >= kTimedTakeAparts);

  // carried on: its pool comes with the first run's times
  REQUIRE(s.resume().has_value());
  REQUIRE(runsOwn().has_value());
  CHECK(Access::earlierTakeAparts(s) == Times{first->first.finished, first->first.finishedNs});
  unsigned int early = toldThrough();
  REQUIRE(toSavePoint());
  const auto second = Access::takeApartTimes(s);
  REQUIRE(second.has_value());

  // and again: both runs' times
  REQUIRE(s.resume().has_value());
  REQUIRE(runsOwn().has_value());
  CHECK(Access::earlierTakeAparts(s) ==
        Times{first->first.finished + second->first.finished,
              first->first.finishedNs + second->first.finishedNs});
  early += toldThrough();
  CHECK(early > 0);
  REQUIRE(toSavePoint());

  // Solve begins the solve again: nothing of the earlier runs is kept
  REQUIRE(s.start().has_value());
  (void)runsOwn();
  CHECK(Access::earlierTakeAparts(s) == Times{0, 0});
  s.abort();
}

// A run that takes nothing apart is at its save point at once (0), and the
// sliding and stacking runs tell no estimate: a save never stops them.
TEST_CASE("save point estimate: 0 where nothing is taken apart, none on sliding and stacking",
          "[solve][save][parallel]") {
  {
    INFO("assemblies alone");
    SolveOptions o;
    o.disassemble = false;
    o.threads = 2;
    Puzzle p = fresh("Bermuda.xmpuzzle");
    SolveSession s(p, p.getProblem(0), o);
    // prepared apart, so that the search's run starts assembling at once
    REQUIRE(s.prepare().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    CHECK_FALSE(s.progress().savePointMs.has_value());
    REQUIRE(s.resume().has_value());
    const SolveProgress g = s.progress();
    if (g.state == SolveState::Assembling && g.stage != SolveStage::Stopping) {
      CHECK(g.savePointMs == 0);
    }
    s.wait();
    CHECK_FALSE(s.progress().savePointMs.has_value());
  }

  {
    // A sliding puzzle's run that does not search its starts (Assemble
    // Only) is an assembly run too: at its save point at once, which Save
    // asks for (Audit S, finding 7: it told none, so Save never asked).
    INFO("a sliding puzzle's assemblies alone");
    SolveOptions o = slideSolve(2);
    o.disassemble = false;
    Puzzle p = manyStarts();
    SolveSession s(p, p.getProblem(0), o);
    REQUIRE(s.prepare().has_value());
    s.wait();
    REQUIRE(s.state() == SolveState::Paused);
    REQUIRE(s.resume().has_value());
    unsigned int told = 0;
    while (isActive(s.state())) {
      const SolveProgress g = s.progress();
      if (g.state == SolveState::Assembling && g.stage != SolveStage::Stopping) {
        CHECK(g.savePointMs == 0);
        told++;
      }
      std::this_thread::yield();
    }
    s.wait();
    INFO(told << " progresses told while it assembled");
    CHECK_FALSE(s.progress().savePointMs.has_value());
  }

  // read all through each run
  const auto noneThrough = [](SolveSession& s) {
    unsigned int active = 0;
    while (isActive(s.state())) {
      const SolveProgress g = s.progress();
      CHECK_FALSE(g.savePointMs.has_value());
      active += isActive(g.state) ? 1 : 0;
      std::this_thread::yield();
    }
    s.wait();
    CHECK_FALSE(s.progress().savePointMs.has_value());
    return active;
  };
  {
    INFO("sliding");
    Puzzle p = manyStarts();
    SolveSession s(p, p.getProblem(0), slideSolve(2));
    REQUIRE(s.start().has_value());
    CHECK(noneThrough(s) > 0);
  }
  {
    INFO("stacking");
    const ScratchDir scratch("savepoint_stacking");
    SolveOptions o;
    o.disassemble = true;
    o.threads = 2;
    o.stacking.workDir = (scratch.path() / "work").string();
    Puzzle p = panexSwap(4);
    SolveSession s(p, p.getProblem(0), o);
    REQUIRE(s.start().has_value());
    CHECK(noneThrough(s) > 0);
  }
}
