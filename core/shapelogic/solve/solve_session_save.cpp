// SPDX-License-Identifier: GPL-3.0-or-later
// The save copy of SolveSession: a running problem as a file holds it
// (SolveSession::saveCopy), the record of a run's start it is made from,
// and the save asked of a sliding run's search (saveSoon). Not in the
// original, which saved a puzzle only while no solve ran.
#include "shapelogic/solve/solve_session.h"

#include "shapelogic/base/assert.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/solve_session_internal.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sl {

namespace {

// What a copy's problem counts, for the words of a save.
void tellCounts(SaveCopy& copy, const Problem& problem) {
  copy.assemblies = problem.numAssembliesKnown() ? problem.getNumAssemblies() : 0;
  copy.solutions = problem.numSolutionsKnown() ? problem.getNumSolutions() : 0;
  copy.saved = problem.getNumberOfSavedSolutions();
}

}  // namespace

// Under controlMutex_ with no run active (launch).
void SolveSession::dropEarlierSolve(std::unique_ptr<Problem>& before) {
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  Problem was = problem_.takeSolveOut();
  // (a second drop of one launch finds nothing left to keep)
  if (!before) {
    before = std::make_unique<Problem>(std::move(was));
  }
}

// Under controlMutex_ with no run active (launch, launchStacking), before
// the run writes anything and before the state says it is active.
void SolveSession::keepSaveStart(std::unique_ptr<Problem> before) {
  auto start = std::make_unique<SaveStart>();
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  if (stacking_) {
    // the run drops what an earlier solve left as it begins (runStacking),
    // and moves it in here then
    start->kind = SaveCopy::Kind::BeforeRun;
  } else if (before) {
    start->kind = SaveCopy::Kind::Left;
    start->whole = std::shared_ptr<const Problem>(std::move(before));
  } else if (problem_.getSolveState() == ProblemState::Solving) {
    // A solve with its position, carried on: the problem as it is but for
    // its saved solutions, which stay where they are. The run changes none
    // of them: it adds (above the mark), removes (dropSolution keeps those)
    // and moves them (the order is kept here).
    start->kind = SaveCopy::Kind::SavePoint;
    Problem bare = problem_.copyWithoutSolutions();
    for (const PendingAssembly& p : problem_.getPending()) {
      bare.addPending(p);
    }
    for (const TiltResult& t : problem_.otherTilts()) {
      bare.setOtherTilt(t);
    }
    start->bare = std::make_shared<const Problem>(std::move(bare));
    start->mark = problem_.lastSolutionId();
    const unsigned int n = problem_.getNumberOfSavedSolutions();
    start->order.reserve(n);
    for (unsigned int i = 0; i < n; i++) {
      start->order.push_back(problem_.getSavedSolution(i).getId());
    }
  } else {
    // nothing dropped and no solve to carry on: an unsolved problem, which
    // holds next to nothing beside what it is
    start->kind = SaveCopy::Kind::Left;
    start->whole = std::make_shared<const Problem>(problem_);
  }
  saveStart_ = std::move(start);
  saveSerial_++;
}

// Under resultsMutex_.
void SolveSession::dropSolution(unsigned int index) {
  SaveStart* start = saveStart_.get();
  if (start != nullptr && start->kind == SaveCopy::Kind::SavePoint &&
      problem_.getSavedSolution(index).getId() <= start->mark) {
    Solution gone = problem_.takeSolution(index);
    const std::uint64_t id = gone.getId();
    start->buried.insert_or_assign(id, std::move(gone));
    return;
  }
  problem_.removeSolution(index);
}

// Under resultsMutex_. From here until the state says the run is over a
// save copy is the problem as this leaves it.
void SolveSession::dropRunResults() {
  problem_.removeAllSolutions();
  saveStart_.reset();
  saveSerial_++;
  slide_.idle = false;
  slide_.found.clear();
  slide_.current.reset();
}

// Under resultsMutex_, of a sliding run that searches its starts
// (SlideRun::idle), the problem being solved: what pause() would leave now,
// with the run's time so far. The start under search and those the run has
// not come to are the problem's assemblies to take up again, in the order a
// pause puts them back. A start the assembly search has handed over since
// the position was taken (SlideRun::found) is left out: the search carried
// on from that position finds it again.
Problem SolveSession::slideCopyNow() const {
  Problem now = problem_.copyWithoutSolutions();
  now.setAssemblerState(slide_.idleAt.text, slide_.idleAt.version);
  for (const PendingAssembly& p : problem_.getPending()) {
    now.addPending(p);
  }
  if (slide_.current) {
    now.addPending(PendingAssembly{*slide_.current, false, 0, 0});
  }
  for (std::size_t i = waitingAt_; i < waiting_.size(); i++) {
    now.addPending(waiting_[i]);
  }
  for (const TiltResult& t : problem_.otherTilts()) {
    now.setOtherTilt(t);
  }
  if (!runTimeAdded_) {
    now.addTimeMs(runMs());
  }
  now.setSearchStats(slide_.searched,
                     std::max(problem_.getSearchDepth(), slide_.moved.value_or(0)),
                     problem_.getTriedApart());
  // where a pause now would cut the move under way (the level search's own
  // word), which the copy carried on makes again from its start: its time
  // so far, as the pause keeps it (not once the ends have met: the halves
  // of the path are not timed). Between two moves nothing is cut.
  if (slide_.halves.half.load(std::memory_order_acquire) == 0 && slide_.move.snapshot().cut) {
    now.setSlideCut(slideCutAt(std::chrono::steady_clock::now()));
  }
  return now;
}

// The saved solutions are what a copy costs, so they are copied a part at
// a time (saveChunkBytes_ a hold of the lock), the run writing between two
// parts. That is sound because no run changes a saved solution: it adds
// them (with new ids), removes them and moves them in the list. So a
// solution copied in an earlier hold is still the one of its id, and the
// copy is done in the hold that finds every solution it needs in hand;
// the rest (the counts, the position, the waiting starts, which ids and in
// which order) is read in that same hold, and is small. What the copy
// says is that one moment.
SaveCopy SolveSession::saveCopy() const {
  const std::size_t chunk = std::max<std::size_t>(
      saveChunkBytes_.load(std::memory_order_relaxed), 1);
  // the solutions in hand, by id; of which run; and how far down the
  // problem's list they were looked for, while the list has not changed
  std::unordered_map<std::uint64_t, Solution> have;
  std::optional<std::uint64_t> serial;
  std::optional<std::uint64_t> version;
  std::optional<bool> lookedLive;
  unsigned int looked = 0;

  // Why a copy of an assembly run is of no save point taken for the save,
  // from the estimate the progress tells (one source for both, so that the
  // words of a save agree with the number the save was judged by); read
  // before the results lock, never under it. A run stopping (a pause, an
  // abort) has nothing to say.
  SaveCopy::NoSavePoint why = SaveCopy::NoSavePoint::None;
  if (!stacking_) {
    const std::lock_guard<std::mutex> lock(runMutex_);
    const SolveState st = state_.load();
    // (a sliding puzzle's run that does not search its starts is one too)
    if (!slideSearches(runOptions_) && isActive(st) && !runStop_.stopRequested()) {
      why = noSavePointWhy(st == SolveState::Preparing, assemblyStop_.stopRequested(),
                           savePointEstimateLocked(st));
    }
  }

  for (;;) {
    SaveCopy out;
    std::optional<Problem> made;
    std::shared_ptr<const Problem> bare;
    std::vector<std::uint64_t> order;
    bool more = false;
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      const SolveState st = state_.load();
      if (!isActive(st)) {
        // no run writes the problem: it is its own copy
        out.kind = st == SolveState::Paused && atSavePoint_.load(std::memory_order_relaxed)
                       ? SaveCopy::Kind::Now
                       : SaveCopy::Kind::None;
        tellCounts(out, problem_);
        return out;
      }
      out.ageMs = runMs();
      if (serial != saveSerial_) {
        // another run's solutions (the owner may have changed them between)
        have.clear();
        version.reset();
        serial = saveSerial_;
      }
      const SaveStart* start = saveStart_.get();
      const bool live = slide_.idle && problem_.getSolveState() == ProblemState::Solving;
      if (!live && start != nullptr && start->whole) {
        out.kind = start->kind;
        out.problem = start->whole;
        if (out.kind == SaveCopy::Kind::Left) {
          out.why = why;
        }
        tellCounts(out, *out.problem);
        return out;
      }
      if (!live && (start == nullptr || start->kind != SaveCopy::Kind::SavePoint)) {
        // The problem itself, whole: a stacking run that has not dropped
        // what the launch found (it does so at once), or a run that has
        // thrown its results away (an abort, a failure) and is about to end.
        out.kind = start != nullptr ? start->kind : SaveCopy::Kind::Left;
        out.problem = std::make_shared<const Problem>(problem_);
        if (out.kind == SaveCopy::Kind::Left) {
          out.why = why;
        }
        tellCounts(out, *out.problem);
        return out;
      }

      // The copy's solutions: every one saved (the solve as it stands), or
      // those of the run's start, in the list or removed from it since.
      std::size_t bytes = 0;
      const auto take = [&have, &bytes, chunk](const Solution& s) {
        if (have.contains(s.getId())) {
          return true;
        }
        if (bytes >= chunk) {
          return false;
        }
        bytes += s.byteEstimate();
        have.emplace(s.getId(), s);
        return true;
      };
      if (version != problem_.solutionsVersion() || lookedLive != live) {
        version = problem_.solutionsVersion();
        lookedLive = live;
        looked = 0;
      }
      const unsigned int n = problem_.getNumberOfSavedSolutions();
      bool all = true;
      while (looked < n) {
        const Solution& s = problem_.getSavedSolution(looked);
        if ((live || s.getId() <= start->mark) && !take(s)) {
          all = false;
          break;
        }
        looked++;
      }
      if (all && !live) {
        for (const auto& [id, s] : start->buried) {
          if (!take(s)) {
            all = false;
            break;
          }
        }
      }
      more = !all;
      if (more) {
        // (nothing else is read in this hold: the next one starts over)
      } else if (live) {
        out.kind = SaveCopy::Kind::Move;
        out.move = slide_.moved;
        made = slideCopyNow();
        order.reserve(n);
        for (unsigned int i = 0; i < n; i++) {
          order.push_back(problem_.getSavedSolution(i).getId());
        }
      } else {
        out.kind = SaveCopy::Kind::SavePoint;
        out.why = why;
        bare = start->bare;
        order = start->order;
      }
    }

    if (more) {
      // the run writes before the next part is taken
      std::this_thread::yield();
      continue;
    }

    // Put together outside the lock: the list in its order, each solution
    // with the id and the stamp it has.
    if (!made) {
      made = *bare;
    }
    std::vector<Solution> list;
    list.reserve(order.size());
    for (const std::uint64_t id : order) {
      const auto at = have.find(id);
      SL_ASSERT_MSG(at != have.end(), "a save copy lacks one of its solutions");
      list.push_back(std::move(at->second));
      have.erase(at);
    }
    made->setSavedSolutions(std::move(list));
    tellCounts(out, *made);
    out.problem = std::make_shared<const Problem>(std::move(*made));
    return out;
  }
}

void SolveSession::saveSoon() {
  // (only a sliding run's level search looks; a request no search takes is
  // dropped as the next run begins)
  if (sliding_ && isActive(state_.load())) {
    slide_.saveSoon.store(true, std::memory_order_release);
  }
}

}  // namespace sl
