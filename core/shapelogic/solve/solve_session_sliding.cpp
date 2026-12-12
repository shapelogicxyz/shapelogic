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
  // the paused run's options kept a window of levels (newest moves only,
  // Efficiency mode), and these do
  const bool wasWindow = sliding::windowApplies(was, slide_.grid);
  const bool nowWindow = sliding::windowApplies(options.sliding, grid);
  // A switch to newest moves only asked to carry a paused search that
  // keeps every level on with a window of levels (windowFromSaved: at a
  // disk stop, Free Disk and Continue, or at Continue): that search is made
  // into the one with the window, its window and keys those these options
  // ask for; as the relaxed puzzle's where they ask for it (the relaxed
  // switch, Efficiency mode's), else of its own puzzle (the window of 3 on
  // a grid, of 4 for a full search). The search made is these options' own
  // either way.
  if (nowWindow && options.sliding.windowFromSaved && before.window == 0) {
    before.window = now.window;
    before.ranked = now.ranked;
    before.relaxed = before.relaxed || now.relaxed;
  }
  // The later relaxed switch (relaxedFromWindow): a paused search of the
  // board's own puzzle with the same window carried on as the relaxed
  // puzzle's (the switch says why where it refuses: 3 or more empty cells)
  if (options.sliding.relaxedFromWindow && options.sliding.windowFromSaved && now.relaxed &&
      !before.relaxed && before.window != 0 && before.window == now.window) {
    before.ranked = now.ranked;
    before.relaxed = true;
  }
  std::vector<std::string_view> names = sliding::namesDiffer(before, now);
  // Free Disk and Continue (SlideSettings::freeDisk) cut it for the switch:
  // only a run that makes the switch (windowFromSaved) carries it on
  const bool cut = !sliding::savedCutFolder(puzzle_, problem_, was.workDir).empty();
  // A run that did so left the search it was made from as it was (or was
  // refused and made nothing): that one may be carried on as well, while it
  // is there, after that run and after any run of the search made that
  // followed it (the search made keeps it until each of its ends has made a
  // level, and where its ends meet first until its path is joined: a path
  // refused there is told with "it is kept", and this is how it is gone
  // back to). Once the search made from it has deleted it (it no longer
  // needed it), these options would begin at the first move beside the
  // search made. Not once it was cut. The search it was made from keeps
  // every level (of the paused run's puzzle, or of the board's own where
  // that run was switched to the relaxed puzzle), or, for the later relaxed
  // switch, the board's own window.
  if (!names.empty() && wasWindow && !cut) {
    sliding::SlidingOptions window = was;
    window.relaxedPuzzle = false;
    window.windowFromSaved = false;
    window.relaxedFromWindow = false;
    const sliding::SlidingOptions sources[] = {sliding::fullOptionsOf(was, false),
                                               sliding::fullOptionsOf(was, true), window};
    for (const sliding::SlidingOptions& from : sources) {
      if (sliding::namesDiffer(sliding::slideNaming(from, slide_.grid), now).empty() &&
          sliding::pendingSavedNamed(puzzle_, problem_, options.sliding)) {
        names.clear();
        break;
      }
    }
  }
  // Such a run is named as the mode's own search, which it made where it
  // could. Where it could not (refused, or stopped before the search was
  // made), or where it carried on a search made from a saved one before
  // that was done as the relaxed puzzle's (SlideSavedAs::Window), what is
  // saved is not the mode's own search: the mode alone, without
  // windowFromSaved, would begin at the first move beside it.
  if (names.empty() && wasWindow && was.windowFromSaved && nowWindow &&
      !options.sliding.windowFromSaved) {
    const sliding::SlideSavedAs as =
        sliding::pendingSavedAs(puzzle_, problem_, options.sliding);
    if (as == sliding::SlideSavedAs::Full || as == sliding::SlideSavedAs::Window ||
        as == sliding::SlideSavedAs::Cut) {
      names.emplace_back("the relaxed puzzle");
    }
  }
  // A cut search is carried on by the switch alone: the same options as
  // the run that cut it, which named it so (or any that make the switch)
  if (cut && !options.sliding.windowFromSaved &&
      sliding::pendingSavedAs(puzzle_, problem_, options.sliding) == sliding::SlideSavedAs::Cut) {
    return "the paused search was cut to free its disk for the switch to newest moves only (Free "
           "Disk and Continue), and only that switch carries it on: set the search options as "
           "they were to carry it on; to search with these instead, Abort, then Solve";
  }
  // nothing saved: a search with other options leaves nothing behind
  if (names.empty() || sliding::savedFolders(puzzle_, problem_, was.workDir).empty()) {
    return "";
  }
  // what Efficiency mode sets is told as the mode, where either run asked
  // for it; else ranked keys, which the relaxed puzzle asks for, with it
  const auto modes = [](std::string_view name) {
    return name == "the window of levels" || name == "ranked keys" || name == "the relaxed puzzle";
  };
  const bool efficient = sliding::efficiencyApplies(was, slide_.grid) ||
                         sliding::efficiencyApplies(options.sliding, grid);
  if (efficient && std::ranges::any_of(names, modes)) {
    std::erase_if(names, modes);
    names.insert(names.begin(), "Efficiency mode");
  } else if (std::ranges::find(names, "the relaxed puzzle") != names.end()) {
    std::erase(names, std::string_view("ranked keys"));
  }
  return sliding::otherSearchRefusal(names);
}

std::optional<sliding::SlidingOptions> SolveSession::pausedSlideOptions() const {
  if (!sliding_ || stacking_ || state_.load() != SolveState::Paused) {
    return std::nullopt;
  }
  return runOptions_.sliding;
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
    // (and nothing of the last run's waiting starts for a save copy)
    slide_.idle = false;
    slide_.found.clear();
    slide_.current.reset();
    slide_.moved.reset();
    slide_.searched = slideProgress_.load(std::memory_order_relaxed);
  }
  // The starts not searched completely are the solve's, not the run's: a
  // solve carried on after a pause (the crash recovery copy's save point
  // pauses and carries on by itself) still has them, and its last run
  // must not say that every arrangement was searched. Only a start that
  // waits to be searched again (a search out of disk) is taken off.
  if (mode != Mode::Resume) {
    // (the solve starts anew: what its searches' levels took says nothing
    // of the ones to come)
    slide_.move.forget();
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
  slide_.cut = false;
  {
    // what an earlier run deleted stays told while the solve is carried on
    const std::lock_guard<std::mutex> lock(failureMutex_);
    slideFreedNote_.clear();
    slideCutNote_.clear();
    if (mode != Mode::Resume) {
      slideFreed_.reset();
    }
  }
  slide_.resume = mode == Mode::Resume;
  slide_.diskHalted = false;
  slide_.savePointCut = false;
  slide_.stopUnsaved = false;
  slide_.carry.clear();
  slide_.edge.clear();
  slide_.folders.clear();
  slide_.edgeRepeats = 0;
  slide_.edgeWindow = 0;
  slide_.abortKept.store(false, std::memory_order_relaxed);
  // Carried on in Efficiency mode after a pause: the starts whose search is
  // carried on from a saved search that keeps every level (the switch reads
  // it, or the search with the window was made from it), which an abort of
  // the search keeps (abort()). Only those: not a path half's search, nor
  // one of another start, nor anything of a search begun in the mode.
  slide_.carrySources.clear();
  slide_.keptFull.clear();
  if (sliding_ && mode == Mode::Resume && sliding::windowApplies(runOptions_.sliding, slide_.grid)) {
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
// as one (no window, no meeting, not cut for the switch: there is nothing
// to go back to in a cut one) and the problem having its start pending
// still. Under resultsMutex_.
bool SolveSession::abortKeepsFull() const {
  return !problem_.getPending().empty() && problem_.getSolveState() == ProblemState::Solving &&
         keptFullSaved();
}

bool SolveSession::keptFullSaved() const {
  if (!sliding_ || slide_.keptFull.empty()) {
    return false;
  }
  // (or, for the later relaxed switch, the board's own search with the
  // window it had: SlideCarrySource::fromWindow)
  return std::ranges::all_of(slide_.keptFull, [](const sliding::SlideCarrySource& s) {
    sliding::detail::SavedSearch st;
    return sliding::detail::readState(s.full, st, true) && !st.met && st.window == s.fromWindow &&
           !st.cutForSwitch;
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
  if (lockSearches(lock) != SearchesLock::Busy) {
    const std::vector<std::string> saved =
        sliding::savedFolders(puzzle_, problem_, runOptions_.sliding.workDir);
    for (const sliding::SlideCarrySource& s : slide_.keptFull) {
      if (std::ranges::find(saved, s.window) != saved.end()) {
        sliding::detail::removeSearchFolder(s.window);
      }
    }
  }
  slide_.keptFull.clear();
  // (the front end knows the note by its first words: problem-note.ts)
  const std::string why =
      "The search the switch made was aborted and deleted. The paused search it was made from "
      "is kept as it was, and the solve stays paused: Continue carries it on, and Abort now "
      "throws it away.";
  addLog(LogLevel::Info, why);
  const std::lock_guard<std::mutex> lock2(failureMutex_);
  note_ = why;
}

void SolveSession::onSlideFreed(const sliding::SlideFreed& freed) {
  // (the folder told as the search names it, the bytes as the log's)
  // (the search it was made from: one that kept every level, or for the
  // later relaxed switch the board's own with its window)
  const std::string which =
      freed.window == 0 ? std::string("The search that kept every level")
                        : "The search that kept only its newest " + std::to_string(freed.window) +
                              " levels at each end";
  std::string note;
  if (freed.deleted) {
    note = which + " (" + sliding::bytesText(freed.bytes) + " in " + freed.folder +
           ") is no longer needed and was deleted" +
           (freed.why.empty() ? "." : ", but for this: " + freed.why + ".");
  } else if (freed.left) {
    // no saved search any more, and not freed yet: not told as deleted
    note = which + " is no longer needed and is being deleted, but " + freed.why + " (" +
           sliding::bytesText(freed.bytes) + " of " + freed.folder +
           " freed so far). What is left is deleted when the search is next carried on.";
  } else {
    note = which + " is no longer needed, but its folder " + freed.folder +
           " was not deleted: " + freed.why + ". It is kept as it is.";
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
    // a search with a window of 4 levels or more whose edge saw a repeat
    // (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 4)
    if (slide_.edgeRepeats > 0) {
      note += std::string(note.empty() ? "" : " ") + "A repeat reached the edge of the window of " +
              std::to_string(slide_.edgeWindow) + " levels the search keeps (" +
              withCommas(slide_.edgeRepeats) + " one-way " +
              (slide_.edgeRepeats == 1 ? "repeat" : "repeats") +
              " found in its oldest level): the moves found are right, but a start with no "
              "solution might not have ended.";
    }
  }
  // and of any run, however it ended: what became of the saved search its
  // slide search was made from, where that was deleted (or kept) in it
  const std::lock_guard<std::mutex> lock(failureMutex_);
  // (what the cut deleted and how the search went on, before what became
  // of the rest of the saved search)
  if (!slideCutNote_.empty()) {
    note += (note.empty() ? "" : " ") + slideCutNote_;
  }
  if (!slideFreedNote_.empty()) {
    note += (note.empty() ? "" : " ") + slideFreedNote_;
  }
  if (through || !note.empty()) {
    note_ = std::move(note);
  }
}

namespace {

// The move under way as the estimate takes it (sliding::slideMoveEstimate):
// what the level search tells of it (`move`), the part of it that visits
// nothing and the moves' times as the progress has them already (`p`), at
// `clock` (sliding::slideClockMs). The move's time is its own, from where it
// began: what the search does between two moves is no work of a move.
sliding::SlideMoveNow slideMoveNow(const sliding::SlideMoveTell::State& move,
                                   const sliding::SlidePhaseProgress& phase,
                                   const SolveProgress& p, std::int64_t clock) {
  using sliding::SlideMoveStage;
  const auto span = [](std::int64_t from, std::int64_t to) {
    return static_cast<std::uint64_t>(std::max<std::int64_t>(to - from, 0));
  };
  sliding::SlideMoveNow now;
  now.stage = move.stage;
  if (move.stage == SlideMoveStage::None) {
    return now;
  }
  now.cut = move.cut;
  // (a move begins after the one before it ended: never longer than the
  // time since then, which the progress read a moment earlier on a clock
  // of its own)
  now.runningMs = std::min(span(move.began, clock), p.slideLevelRunningMs);
  now.forecastMs = sliding::slideNextLevelMs(p.slideLevelMs);
  now.pass = move.pass;
  now.passes = move.passes;
  now.done = move.done;
  now.total = move.total;
  now.takenUp = move.takenUp;
  now.keeps = move.keeps;
  now.keptBytes = move.keptBytes;
  now.heldBytes = move.heldBytes;
  // the pass's expansion, the threads' writing of their runs apart: what
  // they wrote while it expanded, and since
  const std::uint64_t expanding =
      span(move.passSince, move.expandedAt != 0 ? move.expandedAt : clock);
  const std::uint64_t written = std::min(move.writeMs, expanding);
  now.expandMs = expanding - written;
  now.writeMs = written + move.flushMs;
  if (!move.visitedWhole) {
    // the merge beside the move's first pass, which began with it
    now.visitedTotal = phase.visitedTotal.load(std::memory_order_relaxed);
    now.visitedDone =
        std::min(phase.visitedDone.load(std::memory_order_relaxed), now.visitedTotal);
    now.visitedMs = span(move.passSince, clock);
  }
  if (move.stage == SlideMoveStage::Merging && p.slidePhase == sliding::SlidePhase::Merging) {
    // (a later pass's expansion is told as work of its merge, the level it
    // goes through first: SlidePhaseProgress; the merges are what is past it)
    const std::uint64_t expanded = move.pass > 1 ? move.total : 0;
    now.phaseTotal = p.slidePhaseTotal - std::min(p.slidePhaseTotal, expanded);
    now.phaseDone = p.slidePhaseDone - std::min(p.slidePhaseDone, expanded);
    now.phaseMs = span(move.mergeSince, clock);
  } else if (move.stage == SlideMoveStage::Goal && p.slidePhase == sliding::SlidePhase::Goal) {
    now.phaseTotal = p.slidePhaseTotal;
    now.phaseDone = p.slidePhaseDone;
    now.phaseMs = p.slidePhaseMs;
  }
  now.passesDone = move.passesDone;
  now.doneExpandMs = move.doneExpandMs;
  now.doneWriteMs = move.doneWriteMs;
  now.doneMergeMs = move.doneMergeMs;
  const std::size_t side = move.side == 0 ? 0 : 1;
  now.same = move.split.at(side);
  now.other = move.split.at(1 - side);
  return now;
}

}  // namespace

// Of progress(): the slide search taking up its saved search, the part of
// a move that visits no arrangement, the move under way, and what a
// stopping search saves.
void SolveSession::slidingProgress(SolveProgress& p, SolveState st, bool stopping, bool timing,
                                   std::uint64_t earlierMs) const {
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
  // The move under way, while the search makes levels and times them: what
  // a pause now would lose of it, and how long it has left. Between two
  // moves: the one just made until the search is past its end (where a
  // pause wished for the level's end is taken), then the one to come.
  if (const sliding::SlideMoveTell::State move = slide_.move.snapshot();
      isActive(st) && timing && move.searching) {
    sliding::SlideMoveNow now = slideMoveNow(move, slide_.phase, p, sliding::slideClockMs());
    // (what runs before this one did of the move is its work where this run
    // went on from it: else a pause dropped it, and the move is made anew)
    now.earlierMs = move.carried ? earlierMs : 0;
    const sliding::SlideMoveEstimate est = sliding::slideMoveEstimate(now);
    SlideMove m;
    m.made = move.stage == sliding::SlideMoveStage::None && move.made;
    m.level = m.made ? move.depth : move.depth + 1;
    m.runningMs = now.runningMs;
    m.cut = est.cut;
    m.lostMs = est.lostMs;
    m.kept = est.kept;
    m.leftMs = est.leftMs;
    m.leftFrom = est.leftFrom;
    if (move.stage != sliding::SlideMoveStage::None) {
      m.done = move.done;
      m.total = move.total;
      m.part = move.pass;
      m.parts = move.passes;
    }
    m.canWait = p.slideCanWait;
    m.pauseAtEnd = p.slidePauseAtEnd;
    p.slideMove = m;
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
  // a level made in parts because the disk is short, while it is made
  if (const unsigned int parts = slide_.parts.parts.load(std::memory_order_acquire);
      isActive(st) && parts != 0) {
    p.slideParts = parts;
    p.slidePartsSide = slide_.parts.side.load(std::memory_order_relaxed);
    p.slidePartsLevel = slide_.parts.level.load(std::memory_order_relaxed);
    p.slidePartsFreeBytes = slide_.parts.freeBytes.load(std::memory_order_relaxed);
    p.slidePartsNeedBytes = slide_.parts.needBytes.load(std::memory_order_relaxed);
  }
  // the window's edge count, while the run is under way and once it stopped
  if (const unsigned int window = slide_.edge.window.load(std::memory_order_acquire);
      window != 0) {
    p.slideWindow = window;
    p.slideWindowEdge = slide_.edge.repeats.load(std::memory_order_relaxed);
  }
  // the saved search the search was made from, once it has deleted it
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    if (slideFreed_) {
      p.slideFreedFolder = slideFreed_->folder;
      p.slideFreedBytes = slideFreed_->bytes;
      p.slideFreedWindow = slideFreed_->window;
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
    if (p.slideStopping) {
      const sliding::SlideStopProgress& t = slide_.stop;
      // (each flag before what it says is told: the totals are set first)
      p.stopSaving = t.saving.load(std::memory_order_acquire);
      p.stopFlushing = !p.stopSaving && t.flushing.load(std::memory_order_acquire);
      // the save's total is told from the flush on (what it will write)
      if (p.stopSaving || p.stopFlushing) {
        p.stopTotalBytes = t.totalBytes.load(std::memory_order_relaxed);
        p.stopBytes = p.stopSaving
                          ? std::min(t.doneBytes.load(std::memory_order_relaxed), p.stopTotalBytes)
                          : 0;
      }
      if (p.stopFlushing) {
        p.stopFlushTotalBytes = t.flushTotalBytes.load(std::memory_order_relaxed);
        p.stopFlushBytes =
            std::min(t.flushDoneBytes.load(std::memory_order_relaxed), p.stopFlushTotalBytes);
      }
      p.stopMove = t.move.load(std::memory_order_relaxed);
    }
  }
  p.stopDropped = p.stopDropped && p.slideStopping;
}

// What a sliding run does with a start layout: Find Solutions keeps a start
// only when it slides to the goal, and of the starts that end in the same
// picture the one with the fewest moves. Such a run searches it on its own
// thread with the assembly search stopped (searchStarts, searchWaiting); a
// run that only counts or keeps the starts does so in the assembly callback.
bool SolveSession::onSlidingAssembly(Assembly assembly) {
  const SolveOptions& o = runOptions_;
  if (!o.justCount) {
    if (o.disassemble) {
      sliding::SlideSearch search = sliding::slideSearchFor(o.sliding, slide_.grid);
      // (the level search alone tells its depth: with a work folder it has
      // a save point at each level's end from here on, and so have the
      // halves of its path, which keep onLevelEnd: canWaitAtLevelEnd)
      search.onDepth = [this, ends = !search.workDir.empty()](std::uint64_t depth) {
        onSlideDepth(depth);
        if (ends) {
          slide_.levelEnds.store(true, std::memory_order_release);
        }
      };
      search.onLevelEnd = [this] { onSlideLevelEnd(); };
      // A save point does not cut the search short (stopSoft): the level
      // search stops at the end of the level it is on, saved, and its
      // start waits as after a pause; any other search runs to its end.
      search.stop = runToken();
      search.savePoint = assemblyToken();
      // (and a save asked for the level's end stops nothing: saveSoon)
      search.saveSoon = &slide_.saveSoon;
      search.progress = &slideProgress_;
      search.depthProgress = &searchDepth_;
      search.pickingUpSince = &slide_.pickingUpSince;
      search.phase = &slide_.phase;
      search.halves = &slide_.halves;
      search.carry = &slide_.carry;
      search.partsTell = &slide_.parts;
      search.moveTell = &slide_.move;
      search.windowEdgeTell = &slide_.edge;
      search.folderUse = &slide_.folders;
      search.sample = &sample_;
      search.pool = slide_.pool.get();
      search.memoryShare = o.memoryShare.get();
      search.stopProgress = &slide_.stop;
      search.dropKept = dropToken();
      search.resume = slide_.resume;
      search.onLog = [this](LogLevel level, const std::string& text) { addLog(level, text); };
      search.onFreed = [this](const sliding::SlideFreed& freed) { onSlideFreed(freed); };
      slide_.stop.clear();
      slide_.phase.end();
      slide_.halves.end();
      slide_.parts.end();
      slide_.move.searching(false);
      if (searchHook_) {
        searchHook_(search);
      }
      slide_.searching.fetch_add(1, std::memory_order_relaxed);
      // The search reads the problem's definition and the shapes, which
      // nothing changes while the run is active; the lock is for what the
      // run writes, and is not held over a search.
      std::optional<Separation> path;
      trackCarried(assembly, true, sliding::SlideOutcome::Stopped);
      try {
        path = sliding::findSlidePath(puzzle_, problem_, assembly, search);
      } catch (...) {
        slide_.levelEnds.store(false, std::memory_order_release);
        slide_.searching.fetch_sub(1, std::memory_order_relaxed);
        throw;
      }
      slide_.levelEnds.store(false, std::memory_order_release);
      slide_.searching.fetch_sub(1, std::memory_order_relaxed);
      trackCarried(assembly, false, search.outcome);
      if (search.outcome == sliding::SlideOutcome::Stopped) {
        // Stopped at a save point somebody else asked for, with a pause
        // wished for the end of a level kept meanwhile: one asked for after
        // the level's end was told (onSlideLevelEnd found none to take),
        // while the search stopped there and saved itself. The run pauses
        // at that level's end, which is what was wished for: the pause is
        // taken here, before the log's line and the run's end look for it.
        if (savePointRequested()) {
          (void)takeLevelEndAtSavePoint();
        }
        logSlidePause(search);
      }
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

      // What the search came to is written in one hold of the lock, the
      // start counted with it or gone back to wait: a save copy taken beside
      // the run has the start under search until here, and what became of
      // it from here, never both and never neither (saveCopy).
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      keepSlideCut(search);
      slide_.levelTiming = false;
      slide_.current.reset();
      slide_.moved.reset();
      slide_.searched = slideProgress_.load(std::memory_order_relaxed);
      // a window whose oldest level is its edge: the most repeats found there
      if (search.window >= sliding::kSlideEdgeWindow &&
          search.windowEdgeRepeats > slide_.edgeRepeats) {
        slide_.edgeRepeats = search.windowEdgeRepeats;
        slide_.edgeWindow = search.window;
      }
      // Free Disk and Continue cut the saved search for its switch, in this
      // run or an earlier one (SlideSettings::freeDisk): what was deleted,
      // and where the relaxed puzzle's switch could not go on, how it went on
      if (!search.cutFrom.empty()) {
        slide_.cut = true;
        std::string note;
        if (search.cutFreedBytes != 0) {
          note = "To free disk for the switch to newest moves only, " +
                 sliding::bytesText(search.cutFreedBytes) +
                 " of the paused search that the switch never reads (its visited sets and the "
                 "levels below those it takes) was deleted: there is no going back to the search "
                 "as it was.";
        }
        if (!search.boardWindowWhy.empty()) {
          note += (note.empty() ? "" : " ") +
                  std::string("It could not be carried on as the relaxed puzzle's search: ") +
                  search.boardWindowWhy +
                  " It was carried on as the board's own search with newest moves only.";
        }
        const std::lock_guard<std::mutex> cutLock(failureMutex_);
        if (!note.empty()) {
          slideCutNote_ = std::move(note);
        }
      }
      problem_.setSearchStats(problem_.getSearched(),
                              std::max(problem_.getSearchDepth(), reached),
                              problem_.getTriedApart());
      // paused in the middle of this start's search: it is searched again
      // on the next run instead of counted as one with no solution
      if (search.outcome == sliding::SlideOutcome::Stopped) {
        // stopped by a save point (no pause or abort was asked for): the
        // assembly search stops with it, and no other start is searched
        slide_.savePointCut = slide_.savePointCut || !runStopRequested();
        // (one that could not save itself as it stopped is searched again,
        // from its first move or from an earlier save: the run's end does
        // not say that nothing is)
        slide_.stopUnsaved = slide_.stopUnsaved || !search.savedAsStopped;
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
          // (a guard that refused a cut search's switch was gone past, to the
          // board's own window: a refusal after it is that window's)
          slide_.guardWhy = search.fromSavedRefused && search.boardWindowWhy.empty()
                                ? guardWords(search)
                                : std::string();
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
            dropSolution(static_cast<unsigned int>(longer));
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
      countSlideStart();
      return true;
    }
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    problem_.addSolution(std::move(assembly));
    countSlideStart();
    return true;
  }
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  countSlideStart();
  return true;
}

// Under resultsMutex_.
void SolveSession::countSlideStart() {
  problem_.incNumAssemblies();
  trimSavedSolutions(true);
  applyLiveSort();
}

SlideRelaxedPaths SolveSession::slideRelaxedPaths() const {
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  return slide_.relaxed;
}

namespace {

std::uint64_t msBetween(std::chrono::steady_clock::time_point from,
                        std::chrono::steady_clock::time_point to) {
  return to <= from ? 0
                    : static_cast<std::uint64_t>(
                          std::chrono::duration_cast<std::chrono::milliseconds>(to - from).count());
}

}  // namespace

// The problem keeps the times: a move that ends one deeper than the times
// known is timed, with what earlier runs spent on it before a pause cut it
// (Problem::getSlideCut); any other depth is a search beginning (a new
// start, at 0) or carried on (from its saved depth), and the times are cut
// to it or padded with untimed moves (a search saved before the times were
// kept). The cut time is kept while the move it belongs to is the one to
// come, and dropped once it is timed or the search goes on elsewhere. Then
// the next move's clock starts.
void SolveSession::onSlideDepth(std::uint64_t depth) {
  const auto now = std::chrono::steady_clock::now();
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  std::vector<std::uint64_t> ms = problem_.getSlideLevelMs();
  SlideCutTime cut = problem_.getSlideCut();
  if (slide_.levelTiming && depth == ms.size() + 1) {
    const std::uint64_t before = cut.move == depth ? cut.ms : 0;
    ms.push_back(msBetween(slide_.levelStart, now) + before);
    cut = {};
  } else {
    ms.resize(static_cast<std::size_t>(depth), kUntimedMs);
    if (cut.move != depth + 1) {
      cut = {};
    }
  }
  problem_.setSlideLevelMs(std::move(ms));
  problem_.setSlideCut(cut);
  slide_.levelStart = now;
  slide_.levelTiming = true;
  // what a save copy says of the search: this far, with what it has visited
  // (the level to come adds to the count as it is made)
  slide_.moved = depth;
  slide_.searched = slideProgress_.load(std::memory_order_relaxed);
}

// Under resultsMutex_. The move being timed as it would be kept if the
// search stopped at `at`, cutting it: the time earlier runs spent on it and
// what this run has, to `at`; the time held in the work kept of it as it
// is on the disk (keptMs: the earlier runs' kept work, which this run's
// carried-on search leaves in place until the move's expansion ends).
// Nothing new where no move is timed.
SlideCutTime SolveSession::slideCutAt(std::chrono::steady_clock::time_point at) const {
  SlideCutTime cut = problem_.getSlideCut();
  if (!slide_.levelTiming) {
    return cut;
  }
  const std::uint64_t move = problem_.getSlideLevelMs().size() + 1;
  const bool same = cut.move == move;
  return SlideCutTime{move, (same ? cut.ms : 0) + msBetween(slide_.levelStart, at),
                      same ? cut.keptMs : 0};
}

// Under resultsMutex_, as a slide search comes back. A pause that cut the
// move under way short, the search saved as it stopped (so that Continue
// goes on with that move): the move's time so far is kept, to the moment
// the pause was asked for (the save after it is no work on the move), as
// SlideMove::lostMs counts it; and the time held in what the save kept of
// it (keptMs): this run's, with the earlier runs' kept work it went on
// from (a sidecar taken up: their keptMs), or 0
// where the save kept nothing (dropMove, a sidecar not written, nothing to
// keep). Anything else keeps what the problem had: a stop that cut nothing
// (the move ended, and its time was added), a pause while the saved search
// was taken up (no move was timed yet; its kept work as it was), an abort
// (which drops the times), and a search not saved as it stopped or whose
// ends had met (carried on from elsewhere: the next run's first depth
// drops it).
void SolveSession::keepSlideCut(const sliding::SlideSearch& search) {
  if (search.outcome != sliding::SlideOutcome::Stopped || !search.levelCut ||
      !search.savedAsStopped || search.meeting.has_value() || !slide_.levelTiming ||
      runStopKind() != StopKind::Pause) {
    return;
  }
  const auto now = std::chrono::steady_clock::now();
  auto at = now;
  if (const std::int64_t asked = pauseAskedNs_.load(std::memory_order_acquire); asked != 0) {
    const std::chrono::steady_clock::time_point when{
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::nanoseconds(asked))};
    if (when >= slide_.levelStart && when <= now) {
      at = when;
    }
  }
  const SlideCutTime before = problem_.getSlideCut();
  SlideCutTime cut = slideCutAt(at);
  // (a run goes on from kept work in its first move alone, the one the
  // saved state names: a later one has no earlier time, cut when the move
  // before it was made)
  const bool wentOn = search.partsTakenUp != 0 || search.blocksTakenUp != 0;
  const bool kept = (search.blocksKept.has_value() && search.blocksKept->saved) ||
                    search.partsKept > 0;
  cut.keptMs = !kept ? 0
                     : (wentOn && before.move == cut.move ? before.keptMs : 0) +
                           msBetween(slide_.levelStart, at);
  problem_.setSlideCut(cut);
}

// A pause wished for the end of the level becomes the save point's request
// as the level ends: decided by one exchange, so that a call that takes the
// wish back either came first (the search goes on) or too late (the run
// pauses here), never in between; then the token the search looks at next
// is asked for, as pauseAtSavePoint asks it (without its look at the state:
// the run is searching).
void SolveSession::onSlideLevelEnd() {
  SlideRun::LevelEnd asked = SlideRun::LevelEnd::Asked;
  if (slide_.levelEnd.compare_exchange_strong(asked, SlideRun::LevelEnd::Taken,
                                              std::memory_order_acq_rel)) {
    assemblyStop_.request(StopKind::Pause);
  }
}

// Decided by one exchange under the run lock, which pauseAtLevelEnd holds
// from its look at the run to the wish it keeps: a wish kept is taken, and
// one taken back before this stays so. (Lock-free where the search's thread
// takes it, onSlideLevelEnd, the search going on meanwhile; here the search
// that made levels has come back, so a call that still found the run able
// to wait is under way at the most, and the lock waits for it.)
bool SolveSession::takeLevelEndAtSavePoint() {
  const std::lock_guard<std::mutex> lock(runMutex_);
  SlideRun::LevelEnd asked = SlideRun::LevelEnd::Asked;
  return slide_.levelEnd.compare_exchange_strong(asked, SlideRun::LevelEnd::Taken,
                                                 std::memory_order_acq_rel) ||
         asked == SlideRun::LevelEnd::Taken;
}

void SolveSession::logSlidePause(const sliding::SlideSearch& search) {
  // once the two ends of a search with a window met, the moves are those of
  // the searches of its path's halves: no number of the whole search's, and
  // no time (the session times the whole search's moves alone)
  const bool halves = search.meeting.has_value();
  // (an abort throws the search away, and a search that could not save
  // itself is searched again from its start: neither is the pause these
  // lines tell of)
  if (!search.saved || runStopKind() == StopKind::Abort) {
    return;
  }
  if (slide_.levelEnd.load(std::memory_order_acquire) == SlideRun::LevelEnd::Taken) {
    // (not of a search left as it was last saved while it ran, the save as
    // it stopped not written: the levels since are searched again, and the
    // search's own line says where it stands)
    if (search.savedAsStopped) {
      addLog(LogLevel::Info,
             (halves ? std::string("Paused at the end of a move of the path's halves")
                     : "Paused at the end of move " + std::to_string(search.depth)) +
                 ", as asked: nothing to search again.");
    }
    return;
  }
  if (runStopKind() != StopKind::Pause || !search.levelCut) {
    return;
  }
  const std::string why =
      pauseWhy_.load(std::memory_order_acquire) == PauseReason::Shutdown ? " at shutdown" : "";
  if (halves) {
    addLog(LogLevel::Info, "Paused: a move of the path's halves cut short" + why +
                               ", to be searched again at Continue.");
    return;
  }
  // how long the move had run when the pause was asked for (the search has
  // saved itself since, which is no work on the move): the move's own time,
  // from where it began, as the progress told it (SlideMove::lostMs)
  std::string after;
  if (const std::int64_t began = slide_.move.snapshot().began; began != 0) {
    std::int64_t asked = pauseAskedNs_.load(std::memory_order_acquire) / 1000000;
    if (asked == 0) {
      asked = sliding::slideClockMs();
    }
    after =
        " after " + spanWords(static_cast<std::uint64_t>(std::max<std::int64_t>(asked - began, 0)));
  }
  // (what the save kept of the move beside the state, its sidecar written:
  // Continue goes on with it; else it is made again from its start)
  const bool kept = (search.blocksKept.has_value() && search.blocksKept->saved) ||
                    search.partsKept > 0;
  addLog(LogLevel::Info, "Paused: move " + std::to_string(search.depth + 1) + " cut short" + why +
                             after +
                             (kept ? ": its work so far is kept, and Continue goes on with it."
                                   : ", to be searched again at Continue."));
}

// Under resultsMutex_. Whether a missing solution is proven or the search
// gave up (solveThread_c::slidingSummary, word for word).
std::string SolveSession::slidingSummary(const SolveOptions& o) const {
  // Efficiency mode asked to carry a search that keeps every level on with
  // a window of levels, and it could not: why, and the two ways on
  if (slide_.fromSavedRefused && !slide_.guardWhy.empty()) {
    // carried on as the relaxed puzzle's, its guard ended it: a level was
    // searched (and dropped); the app cannot take more levels along
    return "The paused search could not be switched. " + slide_.guardWhy +
           " That level was searched and dropped, and the search carried on is deleted; the "
           "paused search is kept as it was unless you abort. To carry it on as it was, "
           "Continue it without the switch; to search afresh, Abort, then Solve again, as the "
           "relaxed puzzle from the first move or as another search type.";
  }
  if (slide_.fromSavedRefused && slide_.cut) {
    // cut to free its disk for the switch (Free Disk and Continue): there is
    // no going back to it as it was
    return "The paused search could not be switched. " + slide_.diskError +
           " Nothing was searched. It was cut to free its disk for the switch to newest moves "
           "only, and only that switch carries it on: Continue tries it again (with more disk "
           "free if that is what held it); Abort throws it away.";
  }
  if (slide_.fromSavedRefused) {
    return "The paused search could not be switched. " + slide_.diskError +
           " Nothing was searched. To carry it on as it was, keeping every level, Continue it "
           "without the switch; to keep only the newest moves from the first move, Abort, then "
           "Solve.";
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
      return std::string("The search found ") +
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
        return "The search found the solution " + from + ", and the solution, every step a "
               "move of the board, has " + std::to_string(r.relaxedMoves + r.addedMoves) +
               ", at most " + added + " more than the fewest.";
      }
      return "The search found the solutions through the relaxed puzzle, one of them " +
             from + ", and that one, every step a move of the board, has " + added +
             " more, so a solution may be up to " + added + " longer than the shortest.";
    }
    if (r.paths == 1) {
      return "The search found the solution through the relaxed puzzle, where a small piece "
             "alone in a cell may be anywhere in it: the goal is " +
             moves + " from the start there, and the solution, every step a move of the board, "
             "has " +
             std::to_string(r.relaxedMoves + r.addedMoves) + ", so it may be up to " + added +
             " longer than the shortest.";
    }
    return "The search found the solutions through the relaxed puzzle, where a small piece "
           "alone in a cell may be anywhere in it: one, every step a move of the board, has " +
           added + " more than its " + moves + " there, so a solution may be up to " + added +
           " longer than the shortest.";
  }
  return "";
}

}  // namespace sl
