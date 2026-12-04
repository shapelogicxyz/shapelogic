// SPDX-License-Identifier: GPL-3.0-or-later
// The sliding flow of SolveSession (cleanup item 21.3): ported from
// src/lib/solvethread.cpp (the assembly callback's sliding branch,
// slidingSummary) and the original GUI's Continue refusal; the slide
// search's own state is SolveSession::SlideRun.
#include "shapelogic/solve/solve_session.h"

#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/solve_session_internal.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sl {

using namespace session_detail;

namespace {

// Of a search carried on as the relaxed puzzle's from a paused search of
// the board (SlideSearch::carriedFrom): the move it was carried on from,
// both ends' cuts together; 0 for any other search.
unsigned int carriedMove(const sliding::SlideSearch& search) {
  return search.carriedFrom[0] + search.carriedFrom[1];
}

// The arrangements a search visited, for the log: of a search carried on as
// the relaxed puzzle's, a sum of two kinds, told as such.
std::string visitedWords(const sliding::SlideSearch& search) {
  std::string t = withCommas(search.visited) + " arrangements visited";
  if (carriedMove(search) != 0) {
    t += " (" + withCommas(search.carriedVisited) + " of them before move " +
         std::to_string(carriedMove(search)) + ", with every stop told apart)";
  }
  return t;
}

// What the path of a search carried on as the relaxed puzzle's says of its
// moves (docs/SLIDE-RELAXED-SWITCH-PLAN.md, C4): the moves at its meeting,
// H, are a lower bound of the board's fewest, never said to be the relaxed
// puzzle's fewest; a path of H moves has the fewest.
std::string carriedWords(const sliding::SlideSearch& search) {
  const unsigned int h = search.relaxedMoves;
  const unsigned int r = search.addedMoves;
  if (h == 0) {
    // its path broke that bound, and the saved search it was made from was
    // not there to go back to: the path is given with no bound told
    return "carried on from move " + std::to_string(carriedMove(search)) +
           " as the relaxed puzzle; its path broke the bound the search's moves are held to "
           "(the log says how), so nothing is said of how near the fewest moves this "
           "solution's " + std::to_string(r) + " are";
  }
  return "carried on from move " + std::to_string(carriedMove(search)) +
         " as the relaxed puzzle: the board's fewest moves are at least " + std::to_string(h) +
         ", and this solution has " + std::to_string(h + r) +
         (r == 0 ? ": the fewest moves"
                 : ", at most " + std::to_string(r) + " more than the fewest");
}

// Of a search carried on as the relaxed puzzle's that its guard ended
// (SlideSettings::wallExtra: SlideSearch::fromSavedRefused, the last of its
// wallRepeats the guard with a count): what was found, in words for the
// app, which cannot take more levels along (the search's own error says
// how the command line can). Empty for any other refusal.
std::string guardWords(const sliding::SlideSearch& search) {
  if (search.wallRepeats.empty()) {
    return "";
  }
  const sliding::SlideWallRepeats& r = search.wallRepeats.back();
  if (!r.guard || r.levels.empty()) {
    return "";
  }
  const sliding::SlideWallLevel& guard = r.levels.back();
  // (counted in each kind where both reached one: the larger is no more
  // than were found, and a level made in parts stops at the first part
  // that finds one)
  const std::uint64_t found = std::max(guard.twoWay, guard.oneWay);
  if (found == 0) {
    return "";
  }
  return "The first level it made as the relaxed puzzle at the " +
         std::string(r.goalEnd ? "goal" : "start") + " end (" + std::to_string(r.cut + 1) +
         " moves deep there) found at least " + withCommas(found) +
         (found == 1 ? " arrangement" : " arrangements") + " in level " +
         std::to_string(guard.level) +
         " of that end of the paused search, the oldest level taken along, which should hold "
         "none: older levels, which were not taken along, may hold more, and those would be "
         "searched again.";
}

}  // namespace

std::string SolveSession::resumeRefusal(const SolveOptions& options) const {
  if (!sliding_ || stacking_ || state_.load() != SolveState::Paused) {
    return "";
  }
  // every option a saved search is named by, from the one list of them
  // (sliding::SlideNaming: what the search mixes into the name)
  const sliding::SlidingOptions& was = runOptions_.sliding;
  const int grid = sliding::searchGrid(puzzle_, problem_, options.sliding);
  const sliding::SlideNaming now = sliding::slideNaming(options.sliding, grid);
  sliding::SlideNaming before = sliding::slideNaming(was, slide_.grid);
  const bool wasEfficient = sliding::efficiencyApplies(was, slide_.grid);
  const bool nowEfficient = sliding::efficiencyApplies(options.sliding, grid);
  // Efficiency mode asked to carry a paused search that keeps every level
  // on with a window of levels (windowFromSaved): that search is made into
  // the one with the window, its window and keys the mode's
  // (as the relaxed puzzle's where the board has one, else with ranked keys
  // or its levels linked: the search made is the mode's own either way)
  if (nowEfficient && options.sliding.windowFromSaved && before.window == 0) {
    before.window = now.window;
    before.ranked = now.ranked;
    before.relaxed = now.relaxed;
  }
  std::vector<std::string_view> names = sliding::namesDiffer(before, now);
  // A run that did so left the search that keeps every level as it was (or
  // was refused and made nothing): that one may be carried on as well,
  // while it is there, after that run and after any run of the mode that
  // followed it (the search made keeps it until each of its ends has made a
  // level, and where its ends meet first until its path is joined: a path
  // refused there is told with "it is kept", and this is how it is gone
  // back to). Once the search made from it has deleted it (it no longer
  // needed it), these options would begin at the first move beside the
  // search made.
  if (!names.empty() && wasEfficient) {
    sliding::SlidingOptions full = was;
    full.efficiency = false;
    full.windowFromSaved = false;
    if (sliding::namesDiffer(sliding::slideNaming(full, slide_.grid), now).empty() &&
        sliding::pendingSavedNamed(puzzle_, problem_, options.sliding)) {
      names.clear();
    }
  }
  // Such a run is named as the mode's own search, which it made where it
  // could. Where it could not (refused, or stopped before the search was
  // made), or where it carried on a search made from a saved one before
  // that was done as the relaxed puzzle's (SlideSavedAs::Window), what is
  // saved is not the mode's own search: the mode alone, without
  // windowFromSaved, would begin at the first move beside it.
  if (names.empty() && wasEfficient && was.windowFromSaved && nowEfficient &&
      !options.sliding.windowFromSaved) {
    const sliding::SlideSavedAs as =
        sliding::pendingSavedAs(puzzle_, problem_, options.sliding);
    if (as == sliding::SlideSavedAs::Full || as == sliding::SlideSavedAs::Window) {
      names.emplace_back("the relaxed puzzle");
    }
  }
  // nothing saved: a search with other options leaves nothing behind
  if (names.empty() || sliding::savedFolders(puzzle_, problem_, was.workDir).empty()) {
    return "";
  }
  // what Efficiency mode sets is told as the mode
  const auto modes = [](std::string_view name) {
    return name == "the window of levels" || name == "ranked keys" || name == "the relaxed puzzle";
  };
  if ((wasEfficient || nowEfficient) && std::ranges::any_of(names, modes)) {
    std::erase_if(names, modes);
    names.insert(names.begin(), "Efficiency mode");
  }
  std::string differ;
  for (const std::string_view name : names) {
    differ.append(differ.empty() ? "" : ", ").append(name);
  }
  return "the paused search was made with other search options (" + differ +
         "): set them as they were to carry it on; to search with these instead, Abort, then "
         "Solve";
}

void SolveSession::prepareSlideRun(const SolveOptions& o) {
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  (void)sliding::prepareForSolving(puzzle_, problem_);
  // optimized paths: the grid is worked out once a run, from the board
  // as it is now; the problem keeps it with what the run finds
  slide_.grid = sliding::searchGrid(puzzle_, problem_, o.sliding);
  if (slide_.grid > 1) {
    problem_.setSlideGrid(static_cast<unsigned int>(slide_.grid));
  }
  slide_.levelTiming = false;
}

// Every run's, of a puzzle of any kind.
void SolveSession::resetSlideRun(Mode mode) {
  // a sliding run's searches count on from the solve's runs before it
  // (nothing, once Solve has dropped them): the searches add what they
  // visit, so the count while it runs and once it stops is one
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    slideProgress_.store(sliding_ ? problem_.getSearched() : 0, std::memory_order_relaxed);
  }
  // The starts not searched completely are the solve's, not the run's: a
  // solve carried on after a pause (the crash recovery copy's save point
  // pauses and carries on by itself) still has them, and its last run
  // must not say that every arrangement was searched. Only a start that
  // waits to be searched again (a search out of disk) is taken off.
  if (mode != Mode::Resume) {
    slide_.startsCut = 0;
    slide_.startsMet = 0;
    slide_.metMoves = 0;
    slide_.relaxedMet = false;
    slide_.carriedMet = 0;
    slide_.relaxed = SlideRelaxedPaths{};
    slide_.memoryCut = false;
    slide_.memoryStates = 0;
  } else if (slide_.diskHalted && slide_.startsCut > 0) {
    slide_.startsCut--;
  }
  slide_.diskError.clear();
  slide_.diskHeldToFree = false;
  slide_.diskSaved = false;
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    slideDiskStop_.reset();
  }
  slide_.savedUnread.store(false, std::memory_order_release);
  slide_.fromSavedRefused = false;
  slide_.guardWhy.clear();
  {
    // what an earlier run deleted stays told while the solve is carried on
    const std::lock_guard<std::mutex> lock(failureMutex_);
    slideFreedNote_.clear();
    if (mode != Mode::Resume) {
      slideFreed_.reset();
    }
  }
  slide_.resume = mode == Mode::Resume;
  slide_.diskHalted = false;
  slide_.savePointCut = false;
  slide_.carry.clear();
  slide_.abortKept.store(false, std::memory_order_relaxed);
  // Carried on in Efficiency mode after a pause: the starts whose search is
  // carried on from a saved search that keeps every level (the switch reads
  // it, or the search with the window was made from it), which an abort of
  // the search keeps (abort()). Only those: not a path half's search, nor
  // one of another start, nor anything of a search begun in the mode.
  slide_.carrySources.clear();
  slide_.keptFull.clear();
  if (sliding_ && mode == Mode::Resume &&
      sliding::efficiencyApplies(runOptions_.sliding, slide_.grid)) {
    for (const PendingAssembly& p : problem_.getPending()) {
      sliding::SlideCarrySource from =
          sliding::carrySource(puzzle_, problem_, p.assembly, runOptions_.sliding);
      if (!from.full.empty()) {
        slide_.carrySources.emplace_back(p.assembly, std::move(from));
      }
    }
    // an abort before the first start's search begins stops that search
    if (!problem_.getPending().empty() && !slide_.carrySources.empty() &&
        slide_.carrySources.front().first == problem_.getPending().front().assembly) {
      slide_.keptFull.push_back(slide_.carrySources.front().second);
    }
  }
}

void SolveSession::trackCarried(const Assembly& start, bool begins,
                                sliding::SlideOutcome outcome) {
  if (slide_.carrySources.empty()) {
    return;
  }
  const auto it = std::ranges::find_if(slide_.carrySources,
                                       [&](const auto& s) { return s.first == start; });
  if (it == slide_.carrySources.end()) {
    return;
  }
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  const auto kept = std::ranges::find_if(
      slide_.keptFull, [&](const sliding::SlideCarrySource& s) { return s.full == it->second.full; });
  if (begins) {
    if (kept == slide_.keptFull.end()) {
      slide_.keptFull.push_back(it->second);
    }
  } else if (outcome != sliding::SlideOutcome::Stopped && kept != slide_.keptFull.end()) {
    // over by itself (a path, a refusal, the disk): an abort later is not
    // of this search
    slide_.keptFull.erase(kept);
  }
}

// The run's end, of a run whose abort keeps the saved search that keeps
// every level which the search it stopped carries on from (SlideRun::
// keptFull): whether this abort does, that saved search still being there
// as one (no window, no meeting) and the problem having its start pending
// still. Under resultsMutex_.
bool SolveSession::abortKeepsFull() const {
  return !problem_.getPending().empty() && problem_.getSolveState() == ProblemState::Solving &&
         keptFullSaved();
}

bool SolveSession::keptFullSaved() const {
  if (!sliding_ || slide_.keptFull.empty()) {
    return false;
  }
  return std::ranges::all_of(slide_.keptFull, [](const sliding::SlideCarrySource& s) {
    sliding::detail::SavedSearch st;
    return sliding::detail::readState(s.full, st, true) && !st.met && st.window == 0;
  });
}

bool SolveSession::slideAbortKeepsPaused() const {
  if (!isActive(state_.load())) {
    return false;
  }
  // (not abortKeepsFull: while the run searches a start it is not pending,
  // and the stop puts it back before the run's end judges)
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  return keptFullSaved();
}

// abort() after a run that ended on an abort that kept the saved search
// that keeps every level its search carried on from (abortKeepsFull): what
// is left of the search with a window goes (the level search deleted its
// own folder, and its halves theirs), the saved search it was made from
// stays, and so do the other starts' saved searches; the solve stays
// paused, its note saying so.
void SolveSession::abortKeptFull() {
  slide_.carry.clear();
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    slideFreed_.reset();
  }
  FileLock lock;
  if (lockSearches(lock) != FileLock::Outcome::Busy) {
    const std::vector<std::string> saved =
        sliding::savedFolders(puzzle_, problem_, runOptions_.sliding.workDir);
    for (const sliding::SlideCarrySource& s : slide_.keptFull) {
      if (std::ranges::find(saved, s.window) != saved.end()) {
        sliding::detail::removeSearchFolder(s.window);
      }
    }
  }
  slide_.keptFull.clear();
  const std::string why =
      "The search carried on in Efficiency mode was aborted and deleted. The paused search it "
      "was carried on from is kept as it was, and the solve stays paused: Continue carries it "
      "on, and Abort now throws it away.";
  addLog(LogLevel::Info, why);
  const std::lock_guard<std::mutex> lock2(failureMutex_);
  note_ = why;
}

void SolveSession::onSlideFreed(const sliding::SlideFreed& freed) {
  // (the folder told as the search names it, the bytes as the log's)
  std::string note;
  if (freed.deleted) {
    note = "The search that kept every level (" + sliding::bytesText(freed.bytes) + " in " +
           freed.folder + ") is no longer needed and was deleted" +
           (freed.why.empty() ? "." : ", but for this: " + freed.why + ".");
  } else if (freed.left) {
    // no saved search any more, and not freed yet: not told as deleted
    note = "The search that kept every level is no longer needed and is being deleted, but " +
           freed.why + " (" + sliding::bytesText(freed.bytes) + " of " + freed.folder +
           " freed so far). What is left is deleted when the search is next carried on.";
  } else {
    note = "The search that kept every level is no longer needed, but its folder " +
           freed.folder + " was not deleted: " + freed.why + ". It is kept as it is.";
  }
  const std::lock_guard<std::mutex> lock(failureMutex_);
  slideFreedNote_ = std::move(note);
  if (freed.deleted) {
    slideFreed_ = freed;
  }
}

// On the run's thread, as its assembly search and take-aparts are over.
void SolveSession::noteSlideRun(const SolveOptions& o) {
  // whether "no solution" is proven, or the search gave up; not of a run
  // whose search a save point stopped, which is not through
  const bool through =
      sliding_ && o.disassemble && !runStopRequested() && !slide_.savePointCut;
  std::string note;
  if (through) {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    note = slidingSummary(o);
  }
  // and of any run, however it ended: what became of the saved search its
  // slide search was made from, where that was deleted (or kept) in it
  const std::lock_guard<std::mutex> lock(failureMutex_);
  if (!slideFreedNote_.empty()) {
    note += (note.empty() ? "" : " ") + slideFreedNote_;
  }
  if (through || !note.empty()) {
    note_ = std::move(note);
  }
}

// Of progress(): the slide search taking up its saved search, the part of
// a move that visits no arrangement, and what a stopping search saves.
void SolveSession::slidingProgress(SolveProgress& p, SolveState st, bool stopping) const {
  if (const std::int64_t since = slide_.pickingUpSince.load(std::memory_order_relaxed);
      isActive(st) && since != 0) {
    p.slidePickingUp = true;
    p.slidePickingUpMs =
        static_cast<std::uint64_t>(std::max<std::int64_t>(sliding::slideClockMs() - since, 0));
  }
  if (const sliding::SlidePhase part = slide_.phase.phase.load(std::memory_order_acquire);
      isActive(st) && part != sliding::SlidePhase::None) {
    const bool visited = part == sliding::SlidePhase::Visited;
    p.slidePhase = part;
    p.slidePhaseTotal = (visited ? slide_.phase.visitedTotal : slide_.phase.total)
                            .load(std::memory_order_relaxed);
    p.slidePhaseDone = std::min(
        (visited ? slide_.phase.visitedDone : slide_.phase.done).load(std::memory_order_relaxed),
        p.slidePhaseTotal);
    if (const std::int64_t since = slide_.phase.since.load(std::memory_order_relaxed); since != 0) {
      p.slidePhaseMs =
          static_cast<std::uint64_t>(std::max<std::int64_t>(sliding::slideClockMs() - since, 0));
    }
  }
  // carried on as the relaxed puzzle's: its cuts, while it runs and once it
  // paused; and while the switch writes the saved search's levels again,
  // which one of how many
  p.slideCarriedFrom[0] = slide_.carry.from[0].load(std::memory_order_relaxed);
  p.slideCarriedFrom[1] = slide_.carry.from[1].load(std::memory_order_relaxed);
  if (const unsigned int levels = slide_.carry.levels.load(std::memory_order_acquire);
      isActive(st) && levels != 0) {
    p.slideRewriteLevels = levels;
    p.slideRewriteWritten = slide_.carry.written.load(std::memory_order_relaxed);
    p.slideRewriteSide = slide_.carry.side.load(std::memory_order_relaxed);
    p.slideRewriteLevel = slide_.carry.level.load(std::memory_order_relaxed);
  }
  // the saved search the search was made from, once it has deleted it
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    if (slideFreed_) {
      p.slideFreedFolder = slideFreed_->folder;
      p.slideFreedBytes = slideFreed_->bytes;
    }
  }
  // the path's halves, once the two ends met: the depth stays where they did
  if (const unsigned int half = slide_.halves.half.load(std::memory_order_acquire);
      isActive(st) && half != 0) {
    p.slideHalf = half;
    p.slideHalfMoves = slide_.halves.moves.load(std::memory_order_relaxed);
    p.slideHalfDepth = slide_.halves.depth.load(std::memory_order_relaxed);
    if (const std::int64_t since = slide_.halves.since.load(std::memory_order_relaxed);
        since != 0) {
      p.slideHalfMs =
          static_cast<std::uint64_t>(std::max<std::int64_t>(sliding::slideClockMs() - since, 0));
    }
  }
  if (stopping) {
    p.slideStopping = slide_.searching.load(std::memory_order_relaxed) > 0;
    if (p.slideStopping && slide_.stop.saving.load(std::memory_order_acquire)) {
      p.stopSaving = true;
      p.stopTotalBytes = slide_.stop.totalBytes.load(std::memory_order_relaxed);
      p.stopBytes =
          std::min(slide_.stop.doneBytes.load(std::memory_order_relaxed), p.stopTotalBytes);
    }
  }
}

// The sliding branch of the assembly callback: Find Solutions keeps a start
// only when it slides to the goal, and of the starts that end in the same
// picture the one with the fewest moves.
bool SolveSession::onSlidingAssembly(Assembly assembly) {
  const SolveOptions& o = runOptions_;
  if (!o.justCount) {
    if (o.disassemble) {
      sliding::SlideSearch search = sliding::slideSearchFor(o.sliding, slide_.grid);
      search.onDepth = [this](std::uint64_t depth) { onSlideDepth(depth); };
      // A save point does not cut the search short (stopSoft): the level
      // search stops at the end of the level it is on, saved, and its
      // start waits as after a pause; any other search runs to its end.
      search.stop = runToken();
      search.savePoint = assemblyToken();
      search.progress = &slideProgress_;
      search.depthProgress = &searchDepth_;
      search.pickingUpSince = &slide_.pickingUpSince;
      search.phase = &slide_.phase;
      search.halves = &slide_.halves;
      search.carry = &slide_.carry;
      search.sample = &sample_;
      search.pool = slide_.pool.get();
      search.memoryShare = o.memoryShare.get();
      search.stopProgress = &slide_.stop;
      search.resume = slide_.resume;
      search.onLog = [this](LogLevel level, const std::string& text) { addLog(level, text); };
      search.onFreed = [this](const sliding::SlideFreed& freed) { onSlideFreed(freed); };
      slide_.stop.saving.store(false, std::memory_order_relaxed);
      slide_.phase.end();
      slide_.halves.end();
      slide_.searching.fetch_add(1, std::memory_order_relaxed);
      // The search reads the problem's definition and the shapes, which
      // nothing changes while the run is active; the lock is for what the
      // run writes, and is not held over a search.
      std::optional<Separation> path;
      trackCarried(assembly, true, sliding::SlideOutcome::Stopped);
      try {
        path = sliding::findSlidePath(puzzle_, problem_, assembly, search);
      } catch (...) {
        slide_.searching.fetch_sub(1, std::memory_order_relaxed);
        throw;
      }
      slide_.searching.fetch_sub(1, std::memory_order_relaxed);
      trackCarried(assembly, false, search.outcome);
      // the progress counts the next start's depth afresh; the problem keeps
      // the deepest a search went (the run's end read the counter after it
      // was cleared, so a sliding problem kept none)
      const std::uint64_t reached = searchDepth_.exchange(0, std::memory_order_relaxed);
      if (path) {
        addLog(LogLevel::Info,
               "A start layout slides to the goal in " + std::to_string(path->getMoves()) +
                   " moves (" + visitedWords(search) +
                   (carriedMove(search) != 0 ? "; " + carriedWords(search)
                    : search.relaxedSearch
                        ? std::string(", relaxed; ") + std::to_string(search.relaxedMoves) +
                              " moves in the relaxed puzzle, " +
                              std::to_string(search.addedMoves) + " more on the board"
                        : std::string()) +
                   ").");
      } else if (search.outcome == sliding::SlideOutcome::NoPath) {
        addLog(LogLevel::Info, "A start layout does not slide to the goal: all " +
                                   withCommas(search.visited) +
                                   " arrangements it reaches were searched.");
      } else if (search.outcome == sliding::SlideOutcome::Met && search.meeting) {
        addLog(LogLevel::Info,
               "A start layout slides to the goal in " +
                   std::to_string(search.meeting->fromStart + search.meeting->fromGoal) +
                   (carriedMove(search) != 0 ? " or more" : "") + " moves (" +
                   visitedWords(search) + "): the two ends of its search met" +
                   (carriedMove(search) != 0
                        ? ", carried on as the relaxed puzzle from move " +
                              std::to_string(carriedMove(search)) +
                              ", and the board's fewest moves are at least as many"
                        : std::string()) +
                   ". The search was asked for the meeting alone, so it made no path.");
      }

      const std::lock_guard<std::mutex> lock(resultsMutex_);
      slide_.levelTiming = false;
      problem_.setSearchStats(problem_.getSearched(),
                              std::max(problem_.getSearchDepth(), reached),
                              problem_.getTriedApart());
      // paused in the middle of this start's search: it is searched again
      // on the next run instead of counted as one with no solution
      if (search.outcome == sliding::SlideOutcome::Stopped) {
        // stopped by a save point (no pause or abort was asked for): the
        // assembly search stops with it, and no other start is searched
        slide_.savePointCut = slide_.savePointCut || !runStopRequested();
        problem_.addPending(PendingAssembly{std::move(assembly), false, 0, 0});
        return true;
      }
      // The ends met in a search that kept a window of levels and was asked
      // for the meeting alone (SlideSettings::meetingOnly; without it the
      // path comes, made of the search's two halves): the start slides to
      // the goal, in so many moves, but there is no path to keep as a
      // solution. Neither a solution nor a start that does not reach the
      // goal: the run's note says so.
      if (search.outcome == sliding::SlideOutcome::Met) {
        slide_.startsMet++;
        if (search.meeting) {
          const unsigned int moves = search.meeting->fromStart + search.meeting->fromGoal;
          if (slide_.startsMet == 1 || moves < slide_.metMoves) {
            slide_.carriedMet = carriedMove(search);
          }
          slide_.metMoves = slide_.startsMet == 1 ? moves : std::min(slide_.metMoves, moves);
          slide_.relaxedMet = slide_.relaxedMet || search.meeting->relaxed;
        }
      }
      if (search.outcome == sliding::SlideOutcome::Memory ||
          search.outcome == sliding::SlideOutcome::Disk) {
        slide_.startsCut++;
        if (search.outcome == sliding::SlideOutcome::Disk) {
          slide_.diskError = search.error;
          slide_.diskHeldToFree = search.diskHeldToFree;
          slide_.diskSaved = search.saved;
          {
            const std::lock_guard<std::mutex> stopLock(failureMutex_);
            slideDiskStop_ = search.saved ? search.diskStop : std::nullopt;
          }
          // refused before it searched: the saved search is read, and kept
          slide_.fromSavedRefused = search.fromSavedRefused;
          if (search.fromSavedRefused) {
            // (a search its guard refused is deleted: no cut to tell)
            slide_.carry.clear();
          }
          slide_.guardWhy = search.fromSavedRefused ? guardWords(search) : std::string();
          slide_.savedUnread.store(search.savedUnread && !search.fromSavedRefused,
                                   std::memory_order_release);
        }
        // Out of disk: the run pauses with this start pending, so Continue
        // carries its search on once there is more room (the starts after
        // it would only fill the disk with searches of their own). So does
        // a search that could not be saved: Continue searches its start
        // again from the beginning. And so does a start whose saved search
        // could not be read back: it is kept, and Continue tries it again
        // (the drive is back, or a version that reads it runs), where Solve
        // throws it away. Counted and passed over, the solve
        // would go on to its end and be kept as solved, with a start that
        // was never searched to its end.
        if (search.outcome == sliding::SlideOutcome::Disk) {
          slide_.diskHalted = true;
          problem_.addPending(PendingAssembly{std::move(assembly), false, 0, 0});
          return false;
        }
        if (search.outcome == sliding::SlideOutcome::Memory) {
          slide_.memoryCut = true;
          slide_.memoryStates = search.memoryStates;
          memoryShared_ = memoryShared_ || sharedNow(o);
        }
      }
      if (path) {
        // Several starts can slide to the same finished picture. A search
        // never walks in a circle, but a worse start takes more moves to
        // reach that picture. The shortest path to each ending is kept.
        const std::string key = sliding::finalPlacementKey(*path);
        const unsigned int moves = path->getMoves();
        int longer = -1;
        bool keep = true;
        for (unsigned int i = 0; i < problem_.getNumberOfSavedSolutions(); i++) {
          const Separation* old = problem_.getSavedSolution(i).getDisassembly();
          if (old == nullptr || sliding::finalPlacementKey(*old) != key) {
            continue;
          }
          if (old->getMoves() <= moves) {
            keep = false;
          } else {
            longer = static_cast<int>(i);
          }
          break;
        }
        if (keep) {
          // A shorter path to an ending already counted is the same
          // solution: it takes that solution's number. The count of
          // solutions is the count of distinct endings.
          std::uint64_t solNum = problem_.getNumSolutions();
          if (longer >= 0) {
            solNum = problem_.getSavedSolution(static_cast<unsigned int>(longer))
                         .getSolutionNumber();
            problem_.removeSolution(static_cast<unsigned int>(longer));
          }
          // the relaxed puzzle's path replayed: the note says how far from
          // the shortest it may be
          if (search.relaxedSearch) {
            SlideRelaxedPaths& r = slide_.relaxed;
            if (r.paths == 0 || search.addedMoves > r.addedMoves) {
              r.relaxedMoves = search.relaxedMoves;
              r.addedMoves = search.addedMoves;
              r.carriedFrom = carriedMove(search);
            }
            r.paths++;
          }
          problem_.addSolution(std::move(assembly), std::move(*path),
                               problem_.getNumAssemblies(), solNum);
          if (longer < 0) {
            problem_.incNumSolutions();
          }
        }
      }
    } else {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      problem_.addSolution(std::move(assembly));
    }
  }
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  problem_.incNumAssemblies();
  trimSavedSolutions(true);
  applyLiveSort();
  return true;
}

SlideRelaxedPaths SolveSession::slideRelaxedPaths() const {
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  return slide_.relaxed;
}

// The problem keeps the times: a move that ends one deeper than the times
// known is timed; any other depth is a search beginning (a new start, at
// 0) or carried on (from its saved depth), and the times are cut to it or
// padded with untimed moves (a search saved before the times were kept).
// Then the next move's clock starts.
void SolveSession::onSlideDepth(std::uint64_t depth) {
  const auto now = std::chrono::steady_clock::now();
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  std::vector<std::uint64_t> ms = problem_.getSlideLevelMs();
  if (slide_.levelTiming && depth == ms.size() + 1) {
    ms.push_back(static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now - slide_.levelStart).count()));
  } else {
    ms.resize(static_cast<std::size_t>(depth), kUntimedMs);
  }
  problem_.setSlideLevelMs(std::move(ms));
  slide_.levelStart = now;
  slide_.levelTiming = true;
}

// Under resultsMutex_. Whether a missing solution is proven or the search
// gave up (solveThread_c::slidingSummary, word for word).
std::string SolveSession::slidingSummary(const SolveOptions& o) const {
  // Efficiency mode asked to carry a search that keeps every level on with
  // a window of levels, and it could not: why, and the two ways on
  if (slide_.fromSavedRefused && !slide_.guardWhy.empty()) {
    // carried on as the relaxed puzzle's, its guard ended it: a level was
    // searched (and dropped); the app cannot take more levels along
    return "The paused search could not be carried on in Efficiency mode. " + slide_.guardWhy +
           " That level was searched and dropped, and the search carried on is deleted; the "
           "paused search is kept as it was unless you abort. To carry it on as it was, turn "
           "Efficiency mode off, then Continue; to search afresh, Abort, then Solve again, in "
           "Efficiency mode from the first move or in another search type.";
  }
  if (slide_.fromSavedRefused) {
    return "The paused search could not be carried on in Efficiency mode. " + slide_.diskError +
           " Nothing was searched. To carry it on as it was, turn Efficiency mode off, then "
           "Continue; to search in Efficiency mode from the first move, Abort, then Solve.";
  }
  if (slide_.startsCut > 0) {
    std::string msg = withCommas(slide_.startsCut) +
                      (slide_.startsCut == 1 ? " start layout was" : " start layouts were") +
                      " not searched completely";
    if (!slide_.diskError.empty()) {
      msg += ". " + slide_.diskError.substr(0, slide_.diskError.size() - 1);
    } else {
      msg += ": the search reached its memory limit of " + withCommas(slide_.memoryStates) +
             " arrangements";
    }
    msg += ". There may be solutions the solver did not find.";
    if (slide_.savedUnread.load(std::memory_order_acquire)) {
      msg += " Continue tries to carry the saved search on again; Solve throws it away and "
             "searches from the beginning.";
    } else if (!o.settingsPlace.empty() && !slide_.diskError.empty()) {
      msg += slide_.diskHeldToFree
                 ? " Free some disk space to let it go further."
                 : " " + o.settingsPlace + " can give it more Sliding disk space.";
      msg += slide_.diskSaved ? " The search is saved: press Continue to carry it on."
                             : " The search could not be saved: Continue searches this start "
                               "again from the beginning.";
    } else if (!o.settingsPlace.empty() && slide_.memoryCut) {
      msg += memoryShared_ ? " " + sharedMemoryWords(o)
                           : " " + o.settingsPlace + " can give it more Search memory.";
    } else if (slide_.memoryCut && !o.sliding.highMemory) {
      msg += " Try Enable High Memory.";
    }
    return msg;
  }
  // before "no solution": a start whose ends met slides to the goal
  if (slide_.startsMet > 0) {
    const std::string starts =
        withCommas(slide_.startsMet) +
        (slide_.startsMet == 1 ? " start layout slides" : " start layouts slide") +
        " to the goal, in " + std::to_string(slide_.metMoves);
    const std::string alone = " The search was asked for the meeting alone, so no path was made "
                              "and no solution is kept for it.";
    if (slide_.carriedMet != 0) {
      // carried on as the relaxed puzzle's: the moves at the meeting are a
      // lower bound of the board's fewest, not the relaxed puzzle's fewest
      return starts + " or more moves: the two ends of the search carried on from move " +
             std::to_string(slide_.carriedMet) + " as the relaxed puzzle met after " +
             std::to_string(slide_.metMoves) + (slide_.startsMet == 1 ? "" : " at the fewest") +
             ", and the board's fewest moves are at least that." + alone;
    }
    if (slide_.relaxedMet) {
      // the relaxed puzzle's moves: the board's fewest are no fewer
      return starts + " or more moves: the two ends of the relaxed puzzle's search met after " +
             std::to_string(slide_.metMoves) + (slide_.startsMet == 1 ? "" : " at the fewest") +
             ", and the board takes no fewer." + alone;
    }
    return starts + (slide_.startsMet == 1 ? "" : " or more") +
           " moves: the two ends of the search met." + alone;
  }
  if (problem_.getNumSolutions() == 0 && problem_.getNumAssemblies() > 0 && slide_.grid > 1) {
    return "Every arrangement optimized paths reach was searched: with the pieces stopping "
           "only on a " +
           std::to_string(slide_.grid) +
           "-cell grid, none reaches the goal. A full search, which tries every stop, may still "
           "find a solution.";
  }
  if (problem_.getNumSolutions() == 0 && problem_.getNumAssemblies() > 0) {
    std::string msg =
        "Every reachable arrangement was searched: this puzzle has no solution "
        "with the current settings.";
    if (!o.sliding.nested && !o.sliding.partialNested) {
      msg += " If a piece can carry pieces that sit inside it, try Allow Nested Slides.";
    } else if (!o.sliding.partialNested) {
      msg += " If a piece can carry pieces that stick out of it, try Allow Partially Nested.";
    }
    // the original's trays were one layer deep, so its text stays for those
    if (!o.sliding.verticalMoves && problem_.resultValid() &&
        problem_.resultShape(puzzle_).getZ() > 1) {
      msg += " If a piece can be lifted over the others, try Allow Vertical Moves.";
    }
    return msg;
  }
  // a solution found through the relaxed puzzle (Efficiency mode) with more
  // moves than the relaxed puzzle's: not proven the fewest, but at most that
  // many more (SlideSearch::addedMoves)
  if (const SlideRelaxedPaths& r = slide_.relaxed;
      problem_.getNumSolutions() > 0 && r.paths > 0 && r.addedMoves > 0) {
    const std::string added =
        std::to_string(r.addedMoves) + (r.addedMoves == 1 ? " move" : " moves");
    const std::string moves = std::to_string(r.relaxedMoves) + " moves";
    if (r.carriedFrom != 0 && r.relaxedMoves == 0) {
      // carried on as the relaxed puzzle's, its path given though it broke
      // the search's bound (SlideSearch::relaxedMoves): nothing is claimed
      return std::string("Efficiency mode found ") +
             (r.paths == 1 ? "the solution" : "the solutions through the relaxed puzzle, one of "
                                              "them") +
             " carried on from move " + std::to_string(r.carriedFrom) +
             " of the paused search as the relaxed puzzle, and its path broke the bound that "
             "search's moves are held to (the log says how). The paused search was no longer "
             "there to go back to, so the solution found is given all the same: it has " +
             added + ", and nothing is known of how near the fewest that is.";
    }
    if (r.carriedFrom != 0) {
      // carried on as the relaxed puzzle's: H is a lower bound of the
      // board's fewest, not the relaxed puzzle's fewest (C4)
      const std::string from = "carried on from move " + std::to_string(r.carriedFrom) +
                               " of the paused search as the relaxed puzzle, where a small "
                               "piece alone in a cell may be anywhere in it: the board's fewest "
                               "moves are at least " +
                               std::to_string(r.relaxedMoves);
      if (r.paths == 1) {
        return "Efficiency mode found the solution " + from + ", and the solution, every step a "
               "move of the board, has " + std::to_string(r.relaxedMoves + r.addedMoves) +
               ", at most " + added + " more than the fewest.";
      }
      return "Efficiency mode found the solutions through the relaxed puzzle, one of them " +
             from + ", and that one, every step a move of the board, has " + added +
             " more, so a solution may be up to " + added + " longer than the shortest.";
    }
    if (r.paths == 1) {
      return "Efficiency mode found the solution through the relaxed puzzle, where a small piece "
             "alone in a cell may be anywhere in it: the goal is " +
             moves + " from the start there, and the solution, every step a move of the board, "
             "has " +
             std::to_string(r.relaxedMoves + r.addedMoves) + ", so it may be up to " + added +
             " longer than the shortest.";
    }
    return "Efficiency mode found the solutions through the relaxed puzzle, where a small piece "
           "alone in a cell may be anywhere in it: one, every step a move of the board, has " +
           added + " more than its " + moves + " there, so a solution may be up to " + added +
           " longer than the shortest.";
  }
  return "";
}

}  // namespace sl
