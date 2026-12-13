// SPDX-License-Identifier: GPL-3.0-or-later
//
// shapelogic_cli: the command line. For brick puzzles it is the original's burrTxt:
// the same options and the same text on stdout (solving with -d, -p, -s,
// -q, -n, -o, taking saved solutions apart again with -x, -a), and --json
// as burrTxt --json, which the comparison harness (tests/oracle) reads.
// --save is burrTxt2's mode: a solve as the GUI runs it (a SolveSession),
// written to a file. Sliding puzzles are solved as burrTxt solved them (the
// start layouts found by the assembler, each searched to the goal; Ctrl-C
// stops a search at the end of its move, a second at once, both saved), and
// so are stacking puzzles (the start stacking searched to the goal by the
// Panex search or the Stacking Solver's own; Ctrl-C stops and saves a Panex
// search). The same command carries a saved search on.
// Ported from src/burrTxt.cpp and src/burrTxt2.cpp of the original.
#include "dot_level.h"
#include "merge_report.h"
#include "options.h"
#include "swaps_report.h"
#include "text_print.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/solution_swaps.h"
#include "shapelogic/app/solve_setup.h"
#include "shapelogic/base/file_lock.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/base/system.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/base/version.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/solve/assembler.h"
#include "shapelogic/solve/disassembler.h"
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/slide_forecast.h"
#include "shapelogic/solve/slide_phase.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_session.h"
#include "shapelogic/solve/solver_type.h"
#include "shapelogic/solve/stack_search.h"
#include "shapelogic/solve/take_apart_pool.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

/// How --save writes the file: with this build's release as its version, as
/// the app does (decision 0062).
sl::io::PuzzleWrite fileWrite() {
  sl::io::PuzzleWrite write;
  write.version = sl::io::fileVersionFor(sl::versionString());
  return write;
}

using sl::cli::Ask;
using sl::cli::Options;

// exit codes (burrTxt's)
constexpr int kExitOk = 0;
constexpr int kExitError = 1;  // the puzzle cannot be solved (--json), a solve failed
constexpr int kExitUsage = 2;  // bad arguments or file

enum class PuzzleKind { Brick, Sliding, Stacking };

PuzzleKind puzzleKind(const sl::Puzzle& puzzle) {
  switch (puzzle.getGridType().getType()) {
    case sl::GridKind::Sliding:
      return PuzzleKind::Sliding;
    case sl::GridKind::Stacking:
      return PuzzleKind::Stacking;
    default:
      return PuzzleKind::Brick;
  }
}

const char* kindName(PuzzleKind k) {
  switch (k) {
    case PuzzleKind::Sliding:
      return "sliding";
    case PuzzleKind::Stacking:
      return "stacking";
    case PuzzleKind::Brick:
      break;
  }
  return "brick";
}

// Lower case, letters and digits only (burrTxt's squash).
std::string squash(std::string_view s) {
  std::string out;
  for (char c : s) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      out += c;
    }
  }
  return out;
}

// --solver for the puzzle's type, with burrTxt's messages for a name of
// another type or of none.
bool pickSolver(PuzzleKind kind, const char* name, Options& o) {
  const std::string n = squash(name);
  if (kind == PuzzleKind::Sliding) {
    // the one sliding solver
    if (n == "sliding" || n == "slidingpuzzlesolver") {
      return true;
    }
    std::fprintf(stderr,
                 "shapelogic_cli: unknown solver '%s' for a sliding puzzle\n"
                 "    use \"Sliding Puzzle Solver\" (also: sliding)\n",
                 name);
    return false;
  }
  if (kind == PuzzleKind::Stacking) {
    if (n == "stacking" || n == "stackingsolver") {
      o.panexSolver = false;
      return true;
    }
    if (n == "panex" || n == "panexsolver") {
      o.panexSolver = true;
      return true;
    }
    std::fprintf(stderr,
                 "shapelogic_cli: unknown solver '%s' for a stacking puzzle\n"
                 "    use \"Stacking Solver\" or \"Panex Solver\" (also: stacking, panex)\n",
                 name);
    return false;
  }
  if (const auto t = sl::solverTypeFromName(name)) {
    o.solver = *t;
    return true;
  }
  std::fprintf(stderr,
               "shapelogic_cli: unknown solver '%s' for a brick puzzle\n"
               "    use \"Complete (ShapeLogic)\" or \"Fast (Crowell)\"\n"
               "    (also: classic, crowell)\n",
               name);
  return false;
}

// What findAssembler said on stderr about its choice.
const char* assemblerLine(sl::AssemblerKind kind) {
  switch (kind) {
    case sl::AssemblerKind::Assembler1:
      return "using assembler 1";
    case sl::AssemblerKind::Assembler0:
      break;
  }
  return "using assembler 0";
}

// burrTxt's messages for the errors of createMatrix: on stderr with --json
// (exit 1), else on stdout (exit 0).
int reportMatrixError(const Options& o, sl::AssemblerError err, int param) {
  std::FILE* out = o.json ? stderr : stdout;
  switch (err) {
    case sl::AssemblerError::TooManyUnits:
      std::fprintf(out, "%i units too many for the result shape\n", param);
      break;
    case sl::AssemblerError::TooFewUnits:
      std::fprintf(out, "%i units too few for the result shape\n", param);
      break;
    case sl::AssemblerError::CannotPlace:
      std::fprintf(out, "Piece %i can be place nowhere in the result shape\n", param);
      break;
    case sl::AssemblerError::PuzzleUnhandable:
      std::fputs("The puzzles contains features not yet supported by burrTxt\n", out);
      break;
    default:
      std::fputs("Oops internal error\n", out);
      break;
  }
  return o.json ? kExitError : kExitOk;
}

// Ctrl-C during a Panex search stops it, and it saves itself; a second one
// quits at once (burrTxt's onInterrupt). The handler only stores: the
// search's stop is a lock-free atomic, so asking it from here is safe.
std::atomic<bool> gInterrupted{false};
std::atomic<const sl::StopSource*> gInterruptStop{nullptr};

extern "C" void onInterrupt(int /*signal*/) {
  if (gInterrupted.exchange(true)) {
    std::_Exit(130);
  }
  if (const sl::StopSource* s = gInterruptStop.load()) {
    s->request(sl::StopKind::Pause);
  }
}

// While it lives, Ctrl-C stops `stop` (once; then it quits).
class InterruptStops {
 public:
  explicit InterruptStops(const sl::StopSource* stop) {
    gInterrupted.store(false);
    gInterruptStop.store(stop);
    was_ = std::signal(SIGINT, onInterrupt);
  }
  ~InterruptStops() {
    std::signal(SIGINT, was_);
    gInterruptStop.store(nullptr);
  }
  InterruptStops(const InterruptStops&) = delete;
  InterruptStops& operator=(const InterruptStops&) = delete;

 private:
  void (*was_)(int) = nullptr;
};

// Ctrl-C during a sliding solve's searches: the first stops the search at
// the end of the move under way, saved with nothing to search again (its
// save point, decision 0034); the second stops it at once, saved at its
// last whole move with that move's work so far beside it where it can keep
// it; the next ends the program as Ctrl-C does by default.
// The handler only counts (lock-free atomics); a thread that watches the
// count (SlideInterruptWatch) does the rest. Usually the third quits; after
// a first that stopped at once, the second (gSlideQuitAt).
std::atomic<int> gSlideInterrupts{0};
std::atomic<int> gSlideQuitAt{3};
static_assert(std::atomic<int>::is_always_lock_free);

extern "C" void onSlideInterrupt(int signal) {
#if defined(_WIN32)
  // (Windows puts the default handler back before it calls this one)
  (void)std::signal(signal, onSlideInterrupt);
#endif
  if (gSlideInterrupts.fetch_add(1) + 1 >= gSlideQuitAt.load()) {
    (void)std::signal(signal, SIG_DFL);
    (void)std::raise(signal);
  }
}

// While it lives (and is on), Ctrl-C is counted as above.
class SlideInterrupts {
 public:
  explicit SlideInterrupts(bool on) : on_(on) {
    if (on_) {
      gSlideInterrupts.store(0);
      gSlideQuitAt.store(3);
      was_ = std::signal(SIGINT, onSlideInterrupt);
    }
  }
  ~SlideInterrupts() {
    if (on_) {
      (void)std::signal(SIGINT, was_);
    }
  }
  SlideInterrupts(const SlideInterrupts&) = delete;
  SlideInterrupts& operator=(const SlideInterrupts&) = delete;

  // The Ctrl-Cs so far.
  [[nodiscard]] static int count() { return gSlideInterrupts.load(); }

 private:
  bool on_;
  void (*was_)(int) = nullptr;
};

// What Ctrl-C did to a sliding solve's search.
enum class SlideInterrupt : std::uint8_t {
  None,
  // stopped at the end of the move under way (the first Ctrl-C)
  LevelEnd,
  // stopped at once (the second, or a first where the search could not wait)
  Now,
};

// --json's "interrupted".
const char* interruptName(SlideInterrupt i) {
  return i == SlideInterrupt::LevelEnd ? "levelEnd" : "now";
}

// A time as the Ctrl-C lines say it (as the solve session's log does):
// "less than a second", "40 s", "24 min", "1 h 32 min".
std::string spanText(std::uint64_t ms) {
  const std::uint64_t seconds = ms / 1000;
  if (seconds < 1) {
    return "less than a second";
  }
  if (seconds < 60) {
    return std::to_string(seconds) + " s";
  }
  const std::uint64_t minutes = (seconds % 3600) / 60;
  if (seconds < 3600) {
    return std::to_string(minutes) + " min";
  }
  return std::to_string(seconds / 3600) + " h" +
         (minutes != 0 ? " " + std::to_string(minutes) + " min" : std::string());
}

// The move under way, as the Ctrl-C lines tell it: not told in the halves
// of a path, nor before the search's first move.
struct MoveTold {
  bool told = false;
  std::uint64_t level = 0;
  // a stop now cuts it short, losing lostMs of work, and keeps its work so
  // far (kept: its time) or none
  bool cut = false;
  std::uint64_t lostMs = 0;
  std::optional<std::uint64_t> keptMs;
  std::optional<std::uint64_t> leftMs;
};

// The first Ctrl-C's line, the search going on to the end of the move.
std::string levelEndLine(const MoveTold& m) {
  if (!m.told) {
    return "Stopping at the end of the move under way. Press Ctrl-C again to stop now: that move "
           "would be searched again.";
  }
  const std::string move = "move " + std::to_string(m.level);
  const std::string left = !m.leftMs         ? std::string("how long it has left is not known yet")
                           : *m.leftMs < 1000 ? std::string("less than a second left")
                                              : "about " + spanText(*m.leftMs) + " left";
  const std::string lost =
      !m.cut              ? "nothing of " + move + " would be lost"
      : m.keptMs          ? "its work so far would be kept for when the search is carried on"
      : m.lostMs < 1000   ? move + " would be searched again"
                          : "the " + spanText(m.lostMs) + " of work on " + move +
                              " would be searched again";
  return "Stopping at the end of " + move + " (" + left + "). Press Ctrl-C again to stop now: " +
         lost + ".";
}

// The second Ctrl-C's line, the search stopping at once.
std::string stopNowLine(const MoveTold& m) {
  const std::string what =
      !m.told    ? std::string("Stopping now.")
      : m.keptMs ? "Stopping now: move " + std::to_string(m.level) +
                      " is cut short, and its work so far is saved for when the search is "
                      "carried on."
      : m.cut    ? "Stopping now: move " + std::to_string(m.level) +
                      " is cut short, to be searched again when the search is carried on."
                 : "Stopping now: nothing of move " + std::to_string(m.level) + " is lost.";
  return what + " A third Ctrl-C quits at once, leaving the search as it was last saved.";
}

// The first Ctrl-C's line where the search cannot wait for the end of a
// move (before its first, over text keys, with no work folder).
constexpr const char* kCannotWaitLine =
    "Stopping now: the search cannot wait for the end of a move here. Press Ctrl-C again to quit "
    "at once, leaving the search as it was last saved.";

// One start's slide search as Ctrl-C stops it: its stop and its save point
// (a source each, one search each: decision 0009), what it tells of the
// move under way, and each move's time, from which the line of the first
// Ctrl-C says what a stop now would lose and how long the move has left
// (slideMoveEstimate, as the solve session works it out).
class SlideStartStops {
 public:
  // The search stops and tells through this; `levelMs` are the moves' times
  // the problem keeps (the forecast's), which the search's depth trims.
  void wire(sl::sliding::SlideSearch& search, std::vector<std::uint64_t> levelMs) {
    levelMs_ = std::move(levelMs);
    search.stop = stop_.token();
    search.savePoint = savePoint_.token();
    search.moveTell = &move_;
    search.phase = &phase_;
    // (the level search alone tells its depth: with a work folder it has a
    // save point at each level's end from here on, and so have the halves
    // of its path)
    search.onDepth = [this, ends = !search.workDir.empty()](std::uint64_t depth) {
      onDepth(depth);
      if (ends) {
        levelEnds_.store(true, std::memory_order_release);
      }
    };
  }

  // Whether the search would stop at the end of the move under way.
  [[nodiscard]] bool canWait() const { return levelEnds_.load(std::memory_order_acquire); }

  void stopAtLevelEnd() {
    did_.store(SlideInterrupt::LevelEnd);
    savePoint_.request(sl::StopKind::Pause);
  }
  void stopNow() {
    did_.store(SlideInterrupt::Now);
    stop_.request(sl::StopKind::Pause);
  }
  [[nodiscard]] SlideInterrupt did() const { return did_.load(); }

  // The move under way now.
  [[nodiscard]] MoveTold told() const {
    const sl::sliding::SlideMoveTell::State move = move_.snapshot();
    MoveTold t;
    if (!move.searching) {
      return t;
    }
    const sl::sliding::SlideMoveEstimate est =
        sl::sliding::slideMoveEstimate(moveNow(move, sl::sliding::slideClockMs()));
    t.told = true;
    t.level = move.stage == sl::sliding::SlideMoveStage::None && move.made ? move.depth
                                                                            : move.depth + 1;
    t.cut = est.cut;
    t.lostMs = est.lostMs;
    if (est.kept) {
      t.keptMs = est.kept->workMs;
    }
    t.leftMs = est.leftMs;
    return t;
  }

 private:
  // SolveSession::onSlideDepth's rule: a move one deeper than the times
  // known is timed; any other depth begins or carries on a search, and the
  // times are cut to it or padded with untimed moves.
  void onDepth(std::uint64_t depth) {
    const std::int64_t now = sl::sliding::slideClockMs();
    const std::lock_guard<std::mutex> lock(timesMutex_);
    if (timing_ && depth == levelMs_.size() + 1) {
      levelMs_.push_back(static_cast<std::uint64_t>(std::max<std::int64_t>(now - levelStart_, 0)));
    } else {
      levelMs_.resize(static_cast<std::size_t>(depth), sl::kUntimedMs);
    }
    levelStart_ = now;
    timing_ = true;
  }

  // The move under way as the estimate takes it: SolveSession's
  // slideMoveNow (solve_session_sliding.cpp) over this search's own tells.
  [[nodiscard]] sl::sliding::SlideMoveNow moveNow(const sl::sliding::SlideMoveTell::State& move,
                                                  std::int64_t clock) const {
    using sl::sliding::SlideMoveStage;
    using sl::sliding::SlidePhase;
    const auto span = [](std::int64_t from, std::int64_t to) {
      return static_cast<std::uint64_t>(std::max<std::int64_t>(to - from, 0));
    };
    sl::sliding::SlideMoveNow now;
    now.stage = move.stage;
    if (move.stage == SlideMoveStage::None) {
      return now;
    }
    now.cut = move.cut;
    {
      const std::lock_guard<std::mutex> lock(timesMutex_);
      // (a move begins after the one before it ended: never longer than
      // the time since then)
      now.runningMs = timing_ ? std::min(span(move.began, clock), span(levelStart_, clock))
                              : span(move.began, clock);
      now.forecastMs = sl::sliding::slideNextLevelMs(levelMs_);
    }
    now.pass = move.pass;
    now.passes = move.passes;
    now.done = move.done;
    now.total = move.total;
    now.takenUp = move.takenUp;
    now.keeps = move.keeps;
    now.keptBytes = move.keptBytes;
    now.heldBytes = move.heldBytes;
    // the pass's expansion, the threads' writing of their runs apart
    const std::uint64_t expanding =
        span(move.passSince, move.expandedAt != 0 ? move.expandedAt : clock);
    const std::uint64_t written = std::min(move.writeMs, expanding);
    now.expandMs = expanding - written;
    now.writeMs = written + move.flushMs;
    if (!move.visitedWhole) {
      now.visitedTotal = phase_.visitedTotal.load(std::memory_order_relaxed);
      now.visitedDone =
          std::min(phase_.visitedDone.load(std::memory_order_relaxed), now.visitedTotal);
      now.visitedMs = span(move.passSince, clock);
    }
    const SlidePhase part = phase_.phase.load(std::memory_order_acquire);
    const std::uint64_t total = phase_.total.load(std::memory_order_relaxed);
    const std::uint64_t done = std::min(phase_.done.load(std::memory_order_relaxed), total);
    if (move.stage == SlideMoveStage::Merging && part == SlidePhase::Merging) {
      // (a later pass's expansion is told as work of its merge, the level
      // it goes through first; the merges are what is past it)
      const std::uint64_t expanded = move.pass > 1 ? move.total : 0;
      now.phaseTotal = total - std::min(total, expanded);
      now.phaseDone = done - std::min(done, expanded);
      now.phaseMs = span(move.mergeSince, clock);
    } else if (move.stage == SlideMoveStage::Goal && part == SlidePhase::Goal) {
      now.phaseTotal = total;
      now.phaseDone = done;
      if (const std::int64_t since = phase_.since.load(std::memory_order_relaxed); since != 0) {
        now.phaseMs = span(since, clock);
      }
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

  sl::StopSource stop_;
  sl::StopSource savePoint_;
  sl::sliding::SlideMoveTell move_;
  sl::sliding::SlidePhaseProgress phase_;
  std::atomic<bool> levelEnds_{false};
  std::atomic<SlideInterrupt> did_{SlideInterrupt::None};
  mutable std::mutex timesMutex_;
  std::vector<std::uint64_t> levelMs_;
  std::int64_t levelStart_ = 0;
  bool timing_ = false;
};

// The first Ctrl-C's line with no start's search under way (preparing, or
// the assembly search finding the next start or ending after the last).
constexpr const char* kBetweenLine =
    "Stopping: the search for start layouts ends here, and no more of them are searched; those "
    "searched so far are kept as they ended. Press Ctrl-C again to quit at once.";

// The run's end after such a Ctrl-C.
constexpr const char* kBetweenEnd =
    "Ctrl-C stopped the solve between start layouts' searches: the start layouts not yet "
    "searched, and any the assembly search had not yet found, were not searched, so solutions "
    "may be missing";

// Ends the program as Ctrl-C does by default.
void quitByInterrupt() {
  (void)std::signal(SIGINT, SIG_DFL);
  (void)std::raise(SIGINT);
}

// The solve's thread is in a start's search when Ctrl-C comes: this thread
// watches the count (SlideInterrupts) and stops the search under way as
// the count asks, printing what it does on stderr. With no search under way
// Ctrl-C stops the assembly search (`assembly`, the run's assembly token),
// so no more starts are found or searched, and the next Ctrl-C quits.
class SlideInterruptWatch {
 public:
  SlideInterruptWatch(bool on, const sl::StopSource& assembly) : on_(on), assembly_(&assembly) {
    if (!on) {
      return;
    }
    thread_ = std::jthread([this](const std::stop_token& stop) {
      std::unique_lock lock(mutex_);
      for (;;) {
        // wakes every 20 ms, or at once on a stop (it answers false for both)
        (void)cv_.wait_for(lock, stop, std::chrono::milliseconds(20), [] { return false; });
        if (stop.stop_requested()) {
          return;
        }
        act(SlideInterrupts::count());
      }
    });
  }
  ~SlideInterruptWatch() {
    if (thread_.joinable()) {
      thread_.request_stop();
      thread_.join();
    }
  }
  SlideInterruptWatch(const SlideInterruptWatch&) = delete;
  SlideInterruptWatch& operator=(const SlideInterruptWatch&) = delete;

  // The start whose search runs from now on: false where a Ctrl-C came
  // before it (the start is not searched). The count is looked at under the
  // same lock, so a Ctrl-C is acted on either as before the search or as in
  // it, never missed between the two.
  [[nodiscard]] bool searching(SlideStartStops& start) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (on_) {
      act(SlideInterrupts::count());
    }
    if (acted_ > 0) {
      return false;
    }
    current_ = &start;
    return true;
  }

  // The start's search has ended. One that a Ctrl-C was taken by but that
  // ended by itself (found, met, nothing left) leaves the assembly search
  // to be stopped here, and the next Ctrl-C quits.
  void searched() {
    const std::lock_guard<std::mutex> lock(mutex_);
    current_ = nullptr;
    if (acted_ > 0) {
      assembly_->request(sl::StopKind::Pause);
      gSlideQuitAt.store(std::min(gSlideQuitAt.load(), acted_ + 1));
    }
  }

  // Ctrl-C was pressed: no start is searched from here on.
  [[nodiscard]] static bool interrupted() { return SlideInterrupts::count() > 0; }

 private:
  // Under mutex_: the Ctrl-Cs not yet acted on.
  void act(int count) {
    if (count <= acted_) {
      return;
    }
    if (current_ == nullptr) {
      // (no search under way: the assembly search ends, no start after it
      // is searched, and the next Ctrl-C quits; two counted before this
      // thread woke quit now)
      assembly_->request(sl::StopKind::Pause);
      if (acted_ == 0) {
        std::fprintf(stderr, "%s\n", kBetweenLine);
        gSlideQuitAt.store(2);
      }
      acted_ = count;
      if (count >= gSlideQuitAt.load()) {
        quitByInterrupt();
      }
      return;
    }
    if (count >= 2 && current_->did() != SlideInterrupt::Now) {
      const MoveTold told = current_->told();
      current_->stopNow();
      std::fprintf(stderr, "%s\n", stopNowLine(told).c_str());
    } else if (acted_ == 0 && current_->canWait()) {
      const MoveTold told = current_->told();
      current_->stopAtLevelEnd();
      std::fprintf(stderr, "%s\n", levelEndLine(told).c_str());
    } else if (acted_ == 0) {
      gSlideQuitAt.store(2);
      current_->stopNow();
      std::fprintf(stderr, "%s\n", kCannotWaitLine);
    }
    acted_ = count;
  }

  bool on_;
  const sl::StopSource* assembly_;
  std::mutex mutex_;
  std::condition_variable_any cv_;
  SlideStartStops* current_ = nullptr;
  int acted_ = 0;
  std::jthread thread_;
};

// How a start's search that Ctrl-C stopped ended, for the run's end: why it
// stopped (a sentence, as the depth limit's reason) and what is saved of it
// (the line after).
struct InterruptEnd {
  std::string reason;
  std::string saved;
};

InterruptEnd interruptEnd(const sl::sliding::SlideSearch& search) {
  const std::string again =
      ": run the same command again to carry it on, or add --restart to start over";
  if (search.meeting) {
    // (once the two ends of a search with a window met, its moves are those
    // of the halves of its path: the meeting is kept, the half searched again)
    return {"Ctrl-C stopped the search while it made the halves of its path.",
            search.saved ? "the search is saved with the meeting of its two ends, and the half of "
                           "its path under way is searched again" +
                               again
                         : std::string("nothing of the search is saved: the same command starts it "
                                       "over")};
  }
  const std::string at = std::to_string(search.depth);
  const std::string next = std::to_string(search.depth + 1);
  const std::string reason = search.levelCut
                                 ? "Ctrl-C stopped the search in move " + next + "."
                                 : "Ctrl-C stopped the search at the end of move " + at + ".";
  if (!search.saved) {
    return {reason, "nothing of the search is saved: the same command starts it over"};
  }
  if (!search.savedAsStopped) {
    return {"Ctrl-C stopped the search.",
            "the search stands as it was last saved, not as it stopped (it was still being taken "
            "up, or the save as it stopped could not be written)" +
                again};
  }
  if (search.levelCut && ((search.blocksKept && search.blocksKept->saved) || search.partsKept > 0)) {
    // (what the save kept of the move, beside the state: the run that
    // carries it on goes on with that move from there)
    return {reason, "the search is saved at move " + at + ", with move " + next +
                        "'s work so far, which it goes on with" + again};
  }
  if (search.levelCut) {
    return {reason, "the search is saved at move " + at + ", its last whole move, and move " +
                        next + " is searched again" + again};
  }
  return {reason, "the search is saved at move " + at + ", with nothing to search again" + again};
}

// Where Panex searches are saved: --panex-dir, else $SHAPELOGIC_PANEX_DIR,
// else the user's cache folder's "panex" (the original's library read the
// variable; the core takes the folder as an option). An empty variable
// counts as unset, as in the engine (sl::defaultSearchFolder).
std::string panexWorkDir(const Options& o) {
  if (o.panexDir != nullptr) {
    return o.panexDir;
  }
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  return sl::defaultSearchFolder(std::getenv("SHAPELOGIC_PANEX_DIR"), sl::userCacheDirectory(),
                                 "panex");
}

// The disk saved levels may take: --panex-disk, else
// $SHAPELOGIC_PANEX_DISK_GB, else 0 (half the free space, at most 200 GB).
// (main has refused a value that is no budget)
std::uint64_t panexDiskBudget(const Options& o) {
  if (o.panexDiskGB > 0) {
    return sl::gbToBytes(o.panexDiskGB).value_or(0);
  }
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  return sl::diskBudgetFromText(std::getenv("SHAPELOGIC_PANEX_DISK_GB"));
}

// The disk budgets the environment gives, read as burrTxt read them
// (atof): an error for one that is no budget (sl::gbToBytes), else empty.
std::string diskEnvironmentError() {
  for (const char* name : {"SHAPELOGIC_PANEX_DISK_GB", "SHAPELOGIC_SLIDE_DISK_GB"}) {
    // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
    if (const char* e = std::getenv(name); e != nullptr && !sl::gbToBytes(std::strtod(e, nullptr))) {
      return std::string(name) + " is \"" + e + "\": a number of GB from 0 to 1000000";
    }
  }
  return "";
}

// A stacking solve's options from the command line (the session's).
sl::stacking::StackingOptions stackingOptions(const Options& o) {
  sl::stacking::StackingOptions s;
  s.solver = o.panexSolver ? sl::stacking::StackingSolver::Panex
                           : sl::stacking::StackingSolver::Shortest;
  s.highMemory = o.highMemory;
  s.workDir = panexWorkDir(o);
  s.diskBudget = panexDiskBudget(o);
  s.towerRule = !o.noTowerRule;
  return s;
}

// One line per rod transfer of a stacking path: lift, cross and drop are
// three states, and a disc's x is the x of the rod it is on
// (printStackPlan).
void printStackPlan(const sl::Separation& path, const sl::Puzzle& puzzle,
                    const sl::Problem& problem) {
  const std::vector<int> rodX = sl::stacking::layoutBoard(puzzle, problem, false).rodX;
  const sl::stacking::RodSet& board = puzzle.getRodSet(problem.getRodSetId());
  auto rodAt = [&](int x) {
    for (unsigned int r = 0; r < rodX.size(); r++) {
      if (rodX[r] == x) {
        return sl::stacking::isPocket(board, r) ? std::string("pocket")
                                                : "rod " + std::to_string(r + 1);
      }
    }
    return std::string("?");
  };
  std::vector<std::string> names;
  for (unsigned int part = 0; part < problem.getNumberOfParts(); part++) {
    for (unsigned int j = 0; j < problem.getPartMaximum(part); j++) {
      std::string nm = "S" + std::to_string(problem.getShapeIdOfPart(part) + 1);
      if (problem.getPartMaximum(part) > 1) {
        nm += " copy " + std::to_string(j + 1);
      }
      names.push_back(nm);
    }
  }
  const unsigned int n = path.getPieceNumber();
  const unsigned int moves = sl::stacking::logicalMoves(path);
  for (unsigned int m = 0; m < moves; m++) {
    const sl::State& a = path.getState(m * sl::stacking::kStepsPerMove);
    const sl::State& b = path.getState((m + 1) * sl::stacking::kStepsPerMove);
    for (unsigned int i = 0; i < n; i++) {
      if (a.getX(i) == b.getX(i)) {
        continue;
      }
      std::printf("%3u: %s from %s to %s\n", m + 1, i < names.size() ? names[i].c_str() : "?",
                  rodAt(a.getX(i)).c_str(), rodAt(b.getX(i)).c_str());
      break;
    }
  }
}

// Takes the lock of a problem's search folders for the solve that follows
// (decision 0035): one solve of a problem at a time works in them. False,
// with the reason on stderr, when another solve holds it; true with no
// lock taken when the search has no folder (`path` empty) or the lock's
// file cannot be made (the search then says what is wrong with the folder).
bool lockSearches(sl::FileLock& lock, const std::string& path) {
  if (path.empty()) {
    return true;
  }
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
  if (lock.tryAcquire(path) == sl::FileLock::Outcome::Busy) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", std::string(sl::kSolvedElsewhere).c_str());
    return false;
  }
  // what solves that crashed left
  (void)sl::removeStaleLocks(std::filesystem::path(path).parent_path());
  return true;
}

// The slide search the command line asks for: burrTxt's flags, and where
// the search keeps its older levels: $SHAPELOGIC_SLIDE_DIR, or else the
// user's cache folder, and $SHAPELOGIC_SLIDE_DISK_GB (the original's
// library read them; the core takes them as options).
sl::sliding::SlidingOptions slidingOptions(const Options& o) {
  sl::sliding::SlidingOptions s;
  s.nested = o.nestedSlides;
  s.partialNested = o.partialNested;
  s.verticalMoves = o.verticalMoves;
  s.anyOrientation = o.anyOrientation;
  s.mirroredOrientations = o.mirroredOrientations;
  s.highMemory = o.highMemory;
  // (an empty variable counts as unset, as in the engine)
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  s.workDir = sl::defaultSearchFolder(std::getenv("SHAPELOGIC_SLIDE_DIR"), sl::userCacheDirectory(),
                                      "sliding");
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  s.diskBudget = sl::diskBudgetFromText(std::getenv("SHAPELOGIC_SLIDE_DISK_GB"));
  // For tests/cli alone, never an option: a disk of so many bytes
  // (SlideSettings::pretendDiskBytes), so that a test can land the free
  // space where it chooses, which a real disk shared with other programs
  // never holds still for
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the environment is read before a thread is started
  if (const char* disk = std::getenv("SHAPELOGIC_TEST_SLIDE_DISK_BYTES"); disk != nullptr) {
    s.pretendDiskBytes = std::strtoull(disk, nullptr, 10);
  }
  s.legacy = o.slideLegacy;
  s.likePiecesApart = o.slideApart;
  s.gridStopsApart = o.slideStopsApart;
  s.plainKeys = o.slidePlainKeys;
  s.packedKeys = o.slidePackedKeys;
  s.packing = o.slidePacking;
  s.minKeyBits = o.slideKeyBits;
  s.oneEnd = o.slideOneEnd;
  s.compression = o.slideCompress;
  s.optimizedPaths = o.optimizedPaths;
  s.grid = o.slideGrid;
  s.maxDepth = o.slideMaxDepth;
  s.window = o.slideWindow;
  s.meetingOnly = o.slideMeetingOnly;
  // (--slide-carry-check asks what it would do)
  s.windowFromSaved = o.slideWindowFromSaved || o.slideCarryCheck;
  s.ranked = o.slideRanked;
  s.relaxed = o.slideRelaxed;
  s.parts = o.slideParts;
  s.wallExtra = o.slideWallExtra;
  s.keepSaved = o.slideKeepSaved;
  s.freeDisk = o.slideFreeDisk;
  s.relaxedFromWindow = o.slideRelaxedFromWindow;
  s.dropHalfBuilt = o.slideDropHalfBuilt;
  s.efficiency = o.slideEfficiency;
  if (o.slideMemoryMb != 0) {
    s.memoryBytes = std::uint64_t{o.slideMemoryMb} * 1000000;
  }
  // where it may write, and how much (decision 0050)
  if (o.slideDiskGB >= 0) {
    s.diskBudget = sl::gbToBytes(o.slideDiskGB).value_or(0);
  }
  s.diskPercent = o.slideDiskPercent;
  s.diskMinFree = sl::gbToBytes(o.slideMinFreeGB).value_or(0);
  s.offload.dir = o.slideOffloadDir;
  s.offload.maxBytes = sl::gbToBytes(o.slideOffloadMaxGB).value_or(0);
  s.offload.maxPercent = o.slideOffloadMaxPercent;
  s.offload.minFree = sl::gbToBytes(o.slideOffloadMinFreeGB).value_or(0);
  s.offload.bytesPerSecond = static_cast<std::uint64_t>(o.slideOffloadMbps * 1e6);
  s.offload.readBytesPerSecond = static_cast<std::uint64_t>(o.slideOffloadReadMbps * 1e6);
  s.offload.readLatencyMs = o.slideOffloadLatencyMs;
  s.offload.whenFull = o.slideOffloadWhenFull;
  s.offload.sameDiskOk = o.slideOffloadSameDisk;
  return s;
}

// A slide search set up for one start, on the threads of `pool`, its stops
// held to `grid` (optimized paths; 0 for every stop).
sl::sliding::SlideSearch slideSearch(const Options& o, sl::ThreadPool* pool, int grid) {
  sl::sliding::SlideSearch search = sl::sliding::slideSearchFor(slidingOptions(o), grid);
  search.pool = pool;
  // --restart: what is left in a start's folder goes too (a saved search
  // whose state could not be read is in no list that discardSaved reads)
  search.resume = !o.restart;
  if (o.slideFiles) {
    search.memoryLevelBytes = 1;
  }
  return search;
}

// --slide-trace: each level of `search` on stderr as it is done, and before
// the first the key the level search runs in; and the search's lines for
// the application's log, the debug ones too (a search carried on, each
// save, what the disk has room for, and why a search stopped short).
// `search` is the one searched (the lines read what the search says of its
// key).
// The line for a search that ended where its two ends met
// (--slide-meeting-only). The relaxed puzzle's moves (--slide-relaxed) are
// said to be its own: the board takes no fewer, and may take more; those of
// a search carried on as the relaxed puzzle's, the board's least.
void printMet(const sl::sliding::SlideMeeting& m) {
  if (const unsigned int cut = m.carriedFrom[0] + m.carriedFrom[1]; cut != 0) {
    // carried on as the relaxed puzzle's (--slide-window-from-saved): the
    // moves at the meeting are a lower bound of the board's fewest, not the
    // relaxed puzzle's fewest
    std::printf("met: %u moves (%u from the start, %u from the goal), carried on from move %u "
                "as the relaxed puzzle: the board's fewest moves are at least %u\n",
                m.fromStart + m.fromGoal, m.fromStart, m.fromGoal, cut,
                m.fromStart + m.fromGoal);
  } else if (m.relaxed) {
    std::printf("met: %u moves in the relaxed puzzle (%u from the start, %u from the goal): "
                "the board takes no fewer\n",
                m.fromStart + m.fromGoal, m.fromStart, m.fromGoal);
  } else {
    std::printf("met: %u moves (%u from the start, %u from the goal)\n",
                m.fromStart + m.fromGoal, m.fromStart, m.fromGoal);
  }
}

void traceSlide(const Options& o, sl::sliding::SlideSearch& search) {
  if (!o.slideTrace) {
    return;
  }
  search.onLog = [](sl::LogLevel level, const std::string& text) {
    std::fprintf(stderr, "%s: %s\n", std::string(sl::logLevelName(level)).c_str(), text.c_str());
  };
  search.onLevel = [&search, told = false](const std::string& line) mutable {
    if (!told) {
      told = true;
      std::fprintf(stderr, "key: %u of %u bits%s\n", search.keyBits, search.keyWidth,
                   search.relaxedSearch ? ", relaxed"
                   : search.rankedKeys  ? ", ranked"
                   : search.packedKeys  ? ", the copies of a piece as one number"
                                        : "");
    }
    std::fprintf(stderr, "%s\n", line.c_str());
  };
}

// --progress: calls `line` once a second on a thread of its own until it
// is destroyed (a ticker; the work stays on the solve's threads).
class ProgressTicker {
 public:
  ProgressTicker(bool on, std::function<void()> line) {
    if (!on) {
      return;
    }
    thread_ = std::jthread([this, line = std::move(line)](const std::stop_token& stop) {
      std::unique_lock lock(mutex_);
      for (;;) {
        // wakes after a second, or at once on a stop (it answers false for both)
        (void)cv_.wait_for(lock, stop, std::chrono::seconds(1), [] { return false; });
        if (stop.stop_requested()) {
          return;
        }
        line();
      }
    });
  }
  ~ProgressTicker() { stop(); }
  ProgressTicker(const ProgressTicker&) = delete;
  ProgressTicker& operator=(const ProgressTicker&) = delete;

  void stop() {
    if (thread_.joinable()) {
      thread_.request_stop();
      thread_.join();
    }
  }

 private:
  std::mutex mutex_;
  std::condition_variable_any cv_;
  std::jthread thread_;
};

double secondsSince(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// The take-apart's settings from the command line.
sl::DisassemblerOptions takeApartOptions(const Options& o, sl::ThreadPool* pool) {
  sl::DisassemblerOptions d;
  d.rotations = o.rotations;
  d.solver = o.solver;
  d.pool = pool;
  d.levelThreads = o.levelThreads;
  d.analysis.fast = o.fastAnalysis;
  if (o.noSimd) {
    d.analysis.kernels = sl::SimdKernels::none();
  }
  d.analysis.rotations.fast = o.fastRotations;
  d.analysis.rotations.anchor = o.rotationAnchor;
  d.analysis.derivedChecks = o.derivedChecks;
  return d;
}

// The assembly search's switches from the command line.
void setSearchSwitches(const Options& o, sl::SearchOptions& search) {
  search.vectorSearch = !o.noSimd;
  search.vectorMemoryBudget = std::uint64_t{o.vectorMemoryMb} << 20;
  search.rowRotationCheck = o.rowRotationCheck;
  search.splitTasks = o.splitTasks;
  search.splitDepth = o.splitDepth;
  if (o.noSimd) {
    search.kernels = sl::SimdKernels::none();
  }
}

// -a: the comment, or the saved solutions of every problem.
int askMode(const Options& o, const sl::Puzzle& puzzle) {
  if (o.ask == Ask::Comment) {
    std::printf("%s\n", puzzle.getComment().c_str());
    return kExitOk;
  }
  for (unsigned int i = 0; i < puzzle.getNumberOfProblems(); i++) {
    const sl::Problem& problem = puzzle.getProblem(i);
    std::printf("problem %u\n", i);
    // the saved ones: a solution limit keeps fewer than were found
    for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
      std::printf("%03u: ", s + 1);
      const sl::Assembly& a = problem.getSavedSolution(s).getAssembly();
      unsigned int pnum = 0;
      for (unsigned int part = 0; part < problem.getNumberOfParts(); part++) {
        for (unsigned int pp = 0; pp < problem.getPartMaximum(part); pp++) {
          if (a.isPlaced(pnum)) {
            std::printf("S%u ", problem.getShapeIdOfPart(part) + 1);
          }
          pnum++;
        }
      }
      std::printf("\n");
      // drawn into the result shape: a stacking problem has none (the
      // original failed an assertion here and died)
      if (o.ask == Ask::SolutionAssemblies && problem.resultValid()) {
        sl::cli::printAssembly(stdout, puzzle, problem, a);
      }
    }
  }
  return kExitOk;
}

// The problems a run works on: -o n, or all with -o all.
struct ProblemRange {
  unsigned int first;
  unsigned int last;  // one past
};

ProblemRange problemRange(const Options& o, const sl::Puzzle& puzzle) {
  return o.allProblems ? ProblemRange{0, puzzle.getNumberOfProblems()}
                       : ProblemRange{o.problem, o.problem + 1};
}

// What --json prints at the end of a solve, summed over its problems.
struct JsonTotals {
  unsigned long assemblies = 0;
  unsigned long solutions = 0;
  sl::cli::BestLevel best;
  double seconds = 0;
  // Sliding: the starts whose search stopped at a limit, not at its end,
  // why the last of them did, and whether a search was saved to carry on.
  // A harness reading "solutions":0 must be able to tell it from a proof.
  unsigned int slideCut = 0;
  std::string slideReason;
  bool slideSaved = false;
  // The switches that would let a search stopped for the disk go on with
  // an offload folder (decision 0054); empty when they would not.
  std::string slideOffload;
  // Of such a search that keeps every level: what Free Disk and Continue
  // would do, keeping its puzzle and as the relaxed puzzle, as JSON with
  // the switches that make it; empty where it cannot be made.
  std::string slideFreeDisk;
  std::string slideFreeDiskRelaxed;
  // Sliding: Ctrl-C stopped the solve ("levelEnd" or "now"); empty when not.
  std::string slideInterrupted;
  // Sliding with --slide-meeting-only: the starts whose search ended where its
  // two ends met, with no path made, and the depths of the one with the
  // fewest moves. "solutions":0 is then no proof either.
  unsigned int slideMet = 0;
  unsigned int slideMetStart = 0;
  unsigned int slideMetGoal = 0;
  // Those moves are the relaxed puzzle's (--slide-relaxed): the board's
  // fewest are no fewer.
  bool slideRelaxedMet = false;
  // Sliding with --slide-window-from-saved: the starts carried on in this run
  // from a saved search that keeps every level.
  unsigned int slideFromSaved = 0;
  // Of a search carried on as the relaxed puzzle's (--slide-window-from-saved):
  // how deep each end was when it was carried on (the last such start's),
  // and each first level's finds in the levels taken along, as JSON.
  std::array<unsigned int, 2> slideCarriedFrom{};
  // Of one carried on by the later relaxed switch (--slide-relaxed-from-window):
  // the window of levels the saved search kept (the last such start's).
  unsigned int slideFromWindow = 0;
  std::vector<std::string> slideWall;
  // Of a search made from a saved search that keeps every level: what
  // became of that saved search once the search no longer needed it
  // (deleted, with the bytes freed, or kept and why), a start each, as JSON.
  std::vector<std::string> slideFreed;
  // --slide-free-disk (or a saved search an earlier run cut for it): the
  // saved search the switch was made from, cut for it, and what the cut
  // freed in this run, a start each, as JSON; where the relaxed puzzle's
  // switch could not go on from it, why (carried on as the board's own).
  std::vector<std::string> slideSwitchCut;
  // Of the searches with a window of 4 levels or more: the window and the
  // most one-way repeats one found at its edge (SlideSearch::
  // windowEdgeRepeats); window 0 when there was none.
  unsigned int slideEdgeWindow = 0;
  std::uint64_t slideEdgeRepeats = 0;
  // --slide-carry-check: what each start's saved search would be made into,
  // as JSON
  std::vector<std::string> carryChecks;
  // Sliding with --slide-relaxed: the solutions found through the relaxed
  // puzzle, and of the one "dotlevel" gives, the relaxed puzzle's moves and
  // how many more it has on the board (with none more the board's fewest).
  unsigned int slideRelaxed = 0;
  bool slideReplayed = false;
  unsigned int slideRelaxedMoves = 0;
  unsigned int slideAddedMoves = 0;
};

// Whether a solve ended because the position a paused solve held could not
// be restored: the problem keeps it (decision 0041), and --restart starts
// over.
bool cannotRestore(sl::AssemblerError e) {
  return e == sl::AssemblerError::CannotRestoreVersion ||
         e == sl::AssemblerError::CannotRestoreSyntax ||
         e == sl::AssemblerError::CannotRestoreInterrupted;
}

// A string for --json: quotes, backslashes (a Windows path) and control
// characters escaped.
std::string jsonText(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
      out.push_back(c);
    } else if (static_cast<unsigned char>(c) < 0x20) {
      char u[8];
      std::snprintf(u, sizeof(u), "\\u%04x", static_cast<unsigned int>(static_cast<unsigned char>(c)));
      out.append(u);
    } else {
      out.push_back(c);
    }
  }
  return out;
}

// What --slide-window-from-saved would make of a saved search, in words.
const char* carryOnWords(sl::sliding::SlideCarryOn on) {
  switch (on) {
    case sl::sliding::SlideCarryOn::Relaxed:
      return "the relaxed puzzle's search, its newest levels written again in the relaxed "
             "puzzle's keys";
    case sl::sliding::SlideCarryOn::Ranked:
      return "a search with a window of levels in ranked keys, its newest levels written again "
             "in them";
    case sl::sliding::SlideCarryOn::Linked:
      return "a search with a window of levels linked to its files";
    case sl::sliding::SlideCarryOn::None:
      break;
  }
  return "nothing";
}

// What Free Disk and Continue would do (--slide-free-disk), in words that
// follow "it ": the room it has, and what it deletes first.
std::string freeDiskWords(const sl::sliding::SlideFreeDisk& f) {
  using sl::sliding::bytesText;
  if (!f.helps) {
    return "has no room: it needs about " + bytesText(f.needBytes) + ", more than the " +
           bytesText(f.roomBytes) + " the search may use even with the " +
           bytesText(f.freesBytes) +
           " of the saved search that the switch never reads deleted; nothing would be deleted";
  }
  if (f.cuts) {
    return "first deletes the " + bytesText(f.freesBytes) +
           " of the saved search that the switch never reads (its visited sets and older "
           "levels: there is no way back to it as it was), then has the " +
           bytesText(f.needBytes) + " it needs, of " + bytesText(f.roomBytes);
  }
  return "has room beside the saved search (it needs about " + bytesText(f.needBytes) + ", of " +
         bytesText(f.roomBytes) + "): nothing of it is deleted first";
}

// The switches that make Free Disk and Continue `f` of a run's search that
// keeps every level (freeDiskOffers: its window, keeping the search's puzzle
// and keys, or with `relaxed` as the relaxed puzzle in ranked keys), added to
// the command as it was.
std::string freeDiskSwitches(const Options& o, const sl::sliding::SlideFreeDisk& f, bool relaxed) {
  return "--slide-window " + std::to_string(f.window) +
         (relaxed && !o.slideRanked ? " --slide-ranked" : "") +
         (relaxed && !o.slideRelaxed ? " --slide-relaxed" : "") +
         " --slide-window-from-saved --slide-free-disk";
}

// The same as JSON, with the switches that make it (none: "null").
std::string freeDiskJson(const std::optional<sl::sliding::SlideFreeDisk>& f,
                         const std::string& switches = "") {
  if (!f) {
    return "null";
  }
  return std::string("{\"helps\":") + (f->helps ? "true" : "false") +
         ",\"cuts\":" + (f->cuts ? "true" : "false") +
         ",\"freesBytes\":" + std::to_string(f->freesBytes) +
         ",\"needBytes\":" + std::to_string(f->needBytes) +
         ",\"roomBytes\":" + std::to_string(f->roomBytes) +
         ",\"window\":" + std::to_string(f->window) +
         (switches.empty() ? std::string() : ",\"switches\":\"" + jsonText(switches) + "\"") +
         "}";
}

// --slide-carry-check of one start, in text.
void printCarryCheck(const sl::sliding::SlideCarryPlan& p) {
  using sl::sliding::bytesText;
  using sl::sliding::SlideCarryOn;
  if (p.carryOn == SlideCarryOn::None) {
    std::printf("carry check: nothing to carry on: %s\n",
                p.why.empty() ? "no search of this start is saved that --slide-window-from-saved "
                                "would make a window of levels of (one that keeps every level, "
                                "from both ends with --nested-slides), or the search with the "
                                "window is saved already"
                              : p.why.c_str());
    std::printf("carry check: nothing was searched or written\n");
    return;
  }
  // (the later relaxed switch: from a search with the window)
  const std::string kept = p.window != 0 ? ", which keeps only its newest " +
                                               std::to_string(p.window) + " levels at each end"
                                         : std::string();
  std::printf("carry check: the saved search in %s%s (the start end %u moves deep, the goal end "
              "%u) would be carried on from move %u as %s, in %s\n",
              p.from.c_str(), kept.c_str(), p.depth[0], p.depth[1], p.depth[0] + p.depth[1],
              carryOnWords(p.carryOn), p.into.c_str());
  for (const sl::sliding::SlideCarryLevel& level : p.levels) {
    std::printf("carry check: level %u of the %s end, %s%s\n", level.level,
                level.side == 0 ? "start" : "goal", bytesText(level.bytes).c_str(),
                level.wall ? ", for the wall" : "");
  }
  if (p.carryOn == SlideCarryOn::Linked) {
    std::printf("carry check: %zu levels, %s, linked (no disk taken; copied where the volume has "
                "no links)\n",
                p.levels.size(), bytesText(p.bytes).c_str());
  } else {
    std::printf("carry check: %zu levels, %s as they are, written again: up to %s on the disk, "
                "of the %s the search may use\n",
                p.levels.size(), bytesText(p.bytes).c_str(), bytesText(p.room).c_str(),
                bytesText(p.roomFree).c_str());
    if (!p.roomWhy.empty()) {
      std::printf("carry check: no room: %s\n", p.roomWhy.c_str());
    }
  }
  if (p.freeDisk) {
    std::printf("carry check: with --slide-free-disk it %s\n", freeDiskWords(*p.freeDisk).c_str());
  }
  std::printf("carry check: nothing was searched or written\n");
}

// --slide-carry-check of one start, as JSON.
std::string carryCheckJson(const sl::sliding::SlideCarryPlan& p) {
  const char* on = p.carryOn == sl::sliding::SlideCarryOn::Relaxed  ? "relaxed"
                   : p.carryOn == sl::sliding::SlideCarryOn::Ranked ? "ranked"
                   : p.carryOn == sl::sliding::SlideCarryOn::Linked ? "linked"
                                                                    : "none";
  std::string levels;
  for (const sl::sliding::SlideCarryLevel& level : p.levels) {
    levels += std::string(levels.empty() ? "" : ",") + "{\"end\":\"" +
              (level.side == 0 ? "start" : "goal") + "\",\"level\":" +
              std::to_string(level.level) + ",\"bytes\":" + std::to_string(level.bytes) +
              ",\"wall\":" + (level.wall ? "true" : "false") + "}";
  }
  const auto textOrNull = [](const std::string& t) {
    return t.empty() ? std::string("null") : "\"" + jsonText(t) + "\"";
  };
  return std::string("{\"carryOn\":\"") + on + "\",\"from\":" + textOrNull(p.from) +
         ",\"into\":" + textOrNull(p.into) + ",\"depth\":[" + std::to_string(p.depth[0]) + "," +
         std::to_string(p.depth[1]) + "]" +
         (p.window != 0 ? ",\"window\":" + std::to_string(p.window) : std::string()) +
         ",\"levels\":[" + levels +
         "],\"bytes\":" + std::to_string(p.bytes) + ",\"room\":" + std::to_string(p.room) +
         ",\"roomFree\":" + std::to_string(p.roomFree) + ",\"roomWhy\":" + textOrNull(p.roomWhy) +
         ",\"freeDisk\":" + freeDiskJson(p.freeDisk) + ",\"why\":" + textOrNull(p.why) + "}";
}

// What the first level made at an end of a search carried on as the relaxed
// puzzle's found again in the levels taken along (SlideWallRepeats), the
// newest level first: those a move that can be made backwards reached, and
// those a one-way move reached, in that level and in no newer one.
// A search with a window of 4 levels or more whose oldest level, the
// window's edge, held a one-way repeat (SlideSearch::windowEdgeRepeats).
void printEdge(unsigned int window, std::uint64_t repeats) {
  std::printf("edge: %llu one-way %s found in the oldest level of the window of %u levels: the "
              "moves found are right, but a start with no solution might not have ended\n",
              static_cast<unsigned long long>(repeats), repeats == 1 ? "repeat" : "repeats",
              window);
}

void printWall(const sl::sliding::SlideWallRepeats& r) {
  std::string levels;
  for (std::size_t i = 0; i < r.levels.size(); i++) {
    const sl::sliding::SlideWallLevel& l = r.levels[i];
    levels += std::string(levels.empty() ? "" : "; ") + "level " + std::to_string(l.level) +
              ": " + std::to_string(l.twoWay) + " two-way, " + std::to_string(l.oneWay) +
              " one-way" + (r.guard && i + 1 == r.levels.size() ? " (the guard)" : "");
  }
  std::printf("wall: the %s end's first level, %u moves deep there, found again in the levels "
              "taken along: %s\n",
              r.goalEnd ? "goal" : "start", r.cut + 1,
              levels.empty() ? "none looked in" : levels.c_str());
}

// What became of the saved search a search was made from, once that search
// no longer needed it (SlideFreed): deleted, with the bytes that freed;
// deleted but for files that could not be, with the bytes freed so far; or
// kept, with why.
void printFreed(const sl::sliding::SlideFreed& f) {
  // (the later relaxed switch's saved search kept its window's levels alone)
  const std::string kept = f.window == 0 ? std::string("every level")
                                         : "only its newest " + std::to_string(f.window) +
                                               " levels at each end";
  if (f.left) {
    std::printf("freed: %llu bytes so far: the saved search in %s, which kept %s and which the "
                "search made from it no longer needs, is deleted but for what could not be: %s\n",
                static_cast<unsigned long long>(f.bytes), f.folder.c_str(), kept.c_str(),
                f.why.c_str());
    return;
  }
  if (!f.deleted) {
    std::printf("freed: nothing: the search no longer needs the saved search it was made from, "
                "but what is in %s is kept as it is: %s\n",
                f.folder.c_str(), f.why.c_str());
    return;
  }
  std::printf("freed: %llu bytes: the saved search in %s, which kept %s and which the search "
              "made from it no longer needs, is deleted%s\n",
              static_cast<unsigned long long>(f.bytes), f.folder.c_str(), kept.c_str(),
              f.why.empty() ? "" : (", but for this: " + f.why).c_str());
}

std::string freedJson(const sl::sliding::SlideFreed& f) {
  return "{\"folder\":\"" + jsonText(f.folder) + "\",\"deleted\":" +
         (f.deleted ? "true" : "false") + (f.left ? ",\"left\":true" : "") +
         ",\"bytes\":" + std::to_string(f.bytes) +
         (f.why.empty() ? std::string() : ",\"why\":\"" + jsonText(f.why) + "\"") + "}";
}

// The saved search Free Disk and Continue cut for the switch (--slide-free-
// disk; SlideSearch::cutFrom): the bytes this run's deletion freed, and where
// the relaxed puzzle's switch could not go on from it, why it was carried on
// as the board's own window.
void printCut(const sl::sliding::SlideSearch& search) {
  std::printf("cut: %llu bytes freed: the saved search in %s, cut for the switch to newest moves "
              "only, names only the levels the switch takes; what it does not name is deleted\n",
              static_cast<unsigned long long>(search.cutFreedBytes), search.cutFrom.c_str());
  if (!search.boardWindowWhy.empty()) {
    std::printf("board window: carried on as the board's own search with a window of levels, not "
                "as the relaxed puzzle's: %s\n",
                search.boardWindowWhy.c_str());
  }
}

std::string cutJson(const sl::sliding::SlideSearch& search) {
  return "{\"folder\":\"" + jsonText(search.cutFrom) +
         "\",\"bytes\":" + std::to_string(search.cutFreedBytes) +
         (search.boardWindowWhy.empty()
              ? std::string()
              : ",\"boardWindow\":\"" + jsonText(search.boardWindowWhy) + "\"") +
         "}";
}

std::string wallJson(const sl::sliding::SlideWallRepeats& r) {
  std::string levels;
  for (const sl::sliding::SlideWallLevel& l : r.levels) {
    levels += std::string(levels.empty() ? "" : ",") + "{\"level\":" + std::to_string(l.level) +
              ",\"twoWay\":" + std::to_string(l.twoWay) + ",\"oneWay\":" +
              std::to_string(l.oneWay) + ",\"inLevel\":" + std::to_string(l.inLevel) + "}";
  }
  return std::string("{\"end\":\"") + (r.goalEnd ? "goal" : "start") +
         "\",\"cut\":" + std::to_string(r.cut) + ",\"guard\":" + (r.guard ? "true" : "false") +
         ",\"levels\":[" + levels + "]}";
}

// The stacking branch of burrTxt's solve: no assembler, one start (the
// file's start stacks) searched to the goal with -d, by the Panex search
// when the Panex Solver is asked for or the puzzle fits that search (as the
// GUI ran the Stacking Solver), else by the Stacking Solver's own. A
// Panex search carries on a saved one (unless --restart), and Ctrl-C
// stops it and saves it. The exit code when the solve ends here.
std::optional<int> solveStacking(const Options& o, const sl::Puzzle& puzzle,
                                 const sl::Problem& problem, JsonTotals& json) {
  if (o.allProblems && !o.json) {
    std::printf("problem: %s\n", problem.getName().c_str());
  }
  const std::string err = sl::stacking::setupError(puzzle, problem);
  if (!err.empty()) {
    std::fprintf(o.json ? stderr : stdout, "%s\n", err.c_str());
    return o.json ? kExitError : kExitOk;
  }
  const auto start = std::chrono::steady_clock::now();
  std::optional<sl::Separation> path;
  sl::stacking::StackSearch search;
  search.highMemory = o.highMemory;
  sl::panex::PanexSearch px;
  px.highMemory = o.highMemory;
  px.threads = o.threads;
  const bool usePanex =
      o.disassemble && sl::panex::runsOnPanexSearch(puzzle, problem, o.panexSolver);
  // held till the search is over
  sl::FileLock searchLock;
  if (usePanex) {
    const std::string why = sl::panex::unsupported(puzzle, problem, !o.panexSolver);
    if (!why.empty()) {
      std::fprintf(stderr, "shapelogic_cli: %s\n", why.c_str());
      return kExitUsage;
    }
    px.anyRules = !o.panexSolver;
    px.workDir = panexWorkDir(o);
    if (!lockSearches(searchLock, sl::panex::solveLockPath(puzzle, problem, px.workDir))) {
      return kExitError;
    }
    px.diskBudget = panexDiskBudget(o);
    px.towerRule = !o.noTowerRule;
    if (o.panexLog) {
      px.onLevel = [](const std::string& line) { std::fprintf(stderr, "%s\n", line.c_str()); };
    }
    if (o.restart) {
      sl::panex::discardSaved(puzzle, problem, px.workDir);
    }
    const std::string saved = sl::panex::savedSearch(puzzle, problem, px.workDir);
    if (!saved.empty() && !o.json) {
      std::printf("continuing %s\n", saved.c_str());
    }
    px.resume = true;
    const sl::StopSource stop;
    px.stop = stop.token();
    const InterruptStops ctrlC(&stop);
    path = sl::panex::solve(puzzle, problem, px);
  } else if (o.disassemble) {
    path = sl::stacking::findStackPath(puzzle, problem, search);
  }
  const double secs = secondsSince(start);
  const unsigned int moves = path ? sl::stacking::logicalMoves(*path) : 0;
  if (o.json) {
    // one start; solved or not, with its transfers (addStacking)
    json.assemblies++;
    if (path) {
      json.solutions++;
      const auto m = static_cast<int>(moves);
      if (!json.best.has || m < json.best.stats.level) {
        json.best.has = true;
        json.best.text = std::to_string(moves);
        json.best.stats = sl::cli::DotLevel{m, m, m, 0};
      }
    }
    json.seconds += secs;
    return std::nullopt;
  }
  if (path && (!o.quiet || o.allProblems)) {
    std::printf("level: %u\n", moves);
  }
  if (path && o.printDisassembly) {
    printStackPlan(*path, puzzle, problem);
  }
  std::printf("1 assemblies and %u solutions found in %.3f seconds%s", path ? 1U : 0U, secs,
              o.disassemble ? "" : " (use -d to search for the moves)");
  if (o.newline) {
    std::printf("\n");
  }
  if (usePanex) {
    std::printf("%s%llu moves deep, %llu stackings, peak %llu MB in memory",
                o.panexSolver ? "panex search: " : "stack search: ",
                static_cast<unsigned long long>(px.depthReached),
                static_cast<unsigned long long>(px.found),
                static_cast<unsigned long long>(px.peakMemory / 1048576));
    if (px.diskBytes != 0) {
      std::printf(", %llu MB on disk (%s)", static_cast<unsigned long long>(px.diskBytes / 1048576),
                  px.levelInterval == 1
                      ? "every level"
                      : ("every " + std::to_string(px.levelInterval) + " levels").c_str());
    }
    std::printf("\n");
    const bool memory = px.outcome == sl::panex::Outcome::Memory;
    if (!path && px.saved) {
      std::printf("%s; it is saved: run the same command again to carry on%s, or add --restart to "
                  "start over\n",
                  memory ? "the search outgrew its memory" : "stopped",
                  memory && !o.highMemory ? " (with --high-memory)" : "");
    } else if (!path && px.savedUnread) {
      std::printf("%s\nnothing was searched: run the same command again to try the saved "
                  "search again, or add --restart to throw it away and start over\n",
                  px.error.c_str());
    } else if (!path) {
      std::printf("%s\n", memory ? (std::string("the search outgrew its memory") +
                                    (o.highMemory ? "" : " (try --high-memory)"))
                                       .c_str()
                       : px.outcome == sl::panex::Outcome::Error
                           ? px.error.c_str()
                           : "every reachable stacking was searched: no solution");
    }
  } else if (o.disassemble && !path) {
    std::printf("%s\n", search.outcome == sl::stacking::StackOutcome::Memory
                            ? (std::string("the search reached its memory limit, so a solution "
                                           "may be missing") +
                               (o.highMemory ? "" : " (try --high-memory)"))
                                  .c_str()
                            : "every reachable stacking was searched: no solution");
  }
  return std::nullopt;
}

// The solve of burrTxt: assemble each problem, take each assembly apart
// with -d, print as asked; --json prints one object at the end.
int solveMode(const Options& o, sl::Puzzle& puzzle) {
  // as burrTxt: the hotspots are set where every orientation keeps them
  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    puzzle.getShape(i).initHotspot();
  }

  if (!o.quiet && !o.json) {
    std::printf(" The puzzle:\n\n");
    sl::cli::printPuzzle(stdout, puzzle);
  }

  const unsigned int budget = o.threads > 0 ? o.threads : sl::hardwareThreads();
  // the take-apart's levels spread over threads of their own, as burrTxt's
  // helper pool: the assembly's are busy
  std::unique_ptr<sl::ThreadPool> takeApartPool;

  JsonTotals json;
  unsigned long& jsonAssemblies = json.assemblies;
  unsigned long& jsonSolutions = json.solutions;
  sl::cli::BestLevel& best = json.best;
  double& jsonSeconds = json.seconds;

  const bool sliding = sl::sliding::isSliding(puzzle);
  const bool stacking = sl::stacking::isStacking(puzzle);
  // a sliding search spreads its levels over threads of its own
  std::unique_ptr<sl::ThreadPool> slidePool;
  // Ctrl-C stops a start's search at the end of its move, a second at once
  // (--slide-carry-check searches nothing)
  const bool slideStops = sliding && o.disassemble && !o.slideCarryCheck;
  // (with no start's search under way, Ctrl-C stops the assembly search
  // through this: one run's token for every problem, as Ctrl-C ends them all)
  const sl::StopSource assemblyStop;
  const SlideInterrupts ctrlC(slideStops);
  SlideInterruptWatch ctrlCWatch(slideStops, assemblyStop);

  const ProblemRange range = problemRange(o, puzzle);
  for (unsigned int pr = range.first; pr < range.last; pr++) {
    sl::Problem& problem = puzzle.getProblem(pr);
    // a stacking problem has no assembly: its start is the file's stacks
    if (stacking) {
      if (const std::optional<int> code = solveStacking(o, puzzle, problem, json)) {
        return *code;
      }
      continue;
    }
    // the original's assemblers failed an assertion on this
    if (!problem.resultValid()) {
      std::fprintf(stderr, "shapelogic_cli: problem %u (%s) has no result shape\n", pr,
                   problem.getName().c_str());
      return kExitUsage;
    }
    // a sliding problem's holes, as a solve sets them up
    if (sliding) {
      sl::sliding::syncMaxHoles(puzzle, problem);
    }

    // the matrix as every solve builds it (sl::solveSetup's rules: a
    // sliding piece held to its start and placed as drawn, or, unplaced,
    // as --any-orientation allows; a tilted tray's pieces kept one face up
    // turned only in the tray), over this program's own options
    sl::MatrixOptions base;
    base.strictColors = o.strictColors;
    base.variableHoleColumns = o.holeColumns;
    const sl::SolveSetup setup =
        sl::solveSetup(puzzle, problem, std::move(base), o.solver,
                       sl::SetupFlags{o.anyOrientation, o.mirroredOrientations, o.flip});
    const sl::MatrixOptions& matrix = setup.matrix;

    const sl::AssemblerKind kind = sl::chooseAssembler(problem, setup.solver);
    if (!o.json) {
      std::fprintf(stderr, "%s\n", assemblerLine(kind));
    }
    std::unique_ptr<sl::Assembler> assembler = sl::makeAssembler(puzzle, problem, setup.solver);
    if (const sl::AssemblerError err = assembler->createMatrix(matrix, sl::StopToken{});
        err != sl::AssemblerError::None) {
      return reportMatrixError(o, err, assembler->errorParam());
    }

    const auto start = std::chrono::steady_clock::now();

    if (o.reduce) {
      if (!o.quiet && !o.json) {
        std::printf("start reduce\n\n");
      }
      const sl::ReduceStats removed = assembler->reduce(assemblyStop.token());
      if (!o.json) {
        std::fprintf(stderr, "removed %u rows and %u columns\n", removed.rows, removed.columns);
      }
      if (!o.quiet && !o.json) {
        std::printf("finished reduce\n\n");
      }
    }

    if (o.allProblems) {
      std::printf("problem: %s\n", problem.getName().c_str());
    }

    sl::ThreadPool pool(budget);
    sl::SearchOptions search;
    search.threads = o.threads;
    search.pool = &pool;
    setSearchSwitches(o, search);

    // The take-apart, on grids that have one (the others, and a puzzle
    // with a tilted tray, report no solutions, where the original aborted;
    // Disassembler::canDisassemble); a sliding "take-apart" is the
    // slide search from each start to the goal. The assemblies are taken
    // apart side by side on threads of their own (burrTxt's disassembler
    // pool), the results printed in the order the assemblies were found; on
    // one thread, or with --no-take-apart-pool, each where it is found.
    const bool takeApart =
        o.disassemble && !sliding && sl::Disassembler::canDisassemble(puzzle);
    const bool pooled = takeApart && o.takeApartPool && budget > 1;
    std::unique_ptr<sl::Disassembler> disassembler;
    sl::TakeApartPoolOptions poolOptions;
    if (takeApart) {
      if (!takeApartPool) {
        takeApartPool = std::make_unique<sl::ThreadPool>(budget);
      }
      if (pooled) {
        // with -t n the search and the take-aparts share the n threads
        const sl::TakeApartThreads threads = sl::takeApartThreads(o.threads, budget);
        if (o.threads > 0) {
          search.threads = threads.search;
        }
        poolOptions.workers = threads.workers;
        poolOptions.besideSearch = threads.beside;
        poolOptions.searchCores = threads.search;
        poolOptions.takeApart = takeApartOptions(o, takeApartPool.get());
      } else {
        disassembler = std::make_unique<sl::Disassembler>(
            puzzle, problem, takeApartOptions(o, takeApartPool.get()));
      }
    }

    // optimized paths: the grid the problem's stops are held to, once
    int slideGrid = 0;
    // held till the problem's searches are over
    sl::FileLock searchLock;
    if (o.disassemble && sliding) {
      // a saved slide search of a start is carried on, unless --restart
      const sl::sliding::SlidingOptions so = slidingOptions(o);
      // (--slide-carry-check writes nothing, the lock's file neither)
      if (!o.slideCarryCheck &&
          !lockSearches(searchLock, sl::sliding::solveLockPath(puzzle, problem, so.workDir))) {
        return kExitError;
      }
      slideGrid = sl::sliding::searchGrid(puzzle, problem, so);
      if (!o.quiet && slideGrid > 1) {
        std::printf("optimized paths: the pieces stop only on a %d-cell grid\n", slideGrid);
      } else if (!o.quiet && o.optimizedPaths && o.slideGrid <= 1) {
        std::printf("optimized paths: the board fits no grid, so every stop is searched\n");
      }
      if (o.restart) {
        sl::sliding::discardSaved(puzzle, problem, so.workDir);
      }
      if (!slidePool) {
        slidePool = std::make_unique<sl::ThreadPool>(budget);
      }
    }

    unsigned long assemblies = 0;
    unsigned long solutions = 0;
    // the fewest moves to each finished picture so far, and the starts whose
    // search stopped at a limit, not at its end
    std::map<std::string, unsigned int> slideBestMoves;
    unsigned int slideStartsCut = 0;
    bool slideMemoryCut = false;
    // why a start's search stopped short: the disk, the depth limit, or
    // (empty) its memory
    std::string slideCutReason;
    std::string slideOffloadHint;
    // a search that keeps every level stopped for the disk: what Free Disk
    // and Continue would do (SlideDiskStop::freeDisk, freeDiskRelaxed)
    std::optional<sl::sliding::SlideFreeDisk> slideFreeDisk;
    std::optional<sl::sliding::SlideFreeDisk> slideFreeDiskRelaxed;
    // what held a search that stopped for the disk: the free space (or a
    // write that failed) where more room on the disk is what helps, else the
    // disk space it may use; and, stopped before the move a pause cut short
    // went on, that move and its room (SlideDiskStop::halfBuilt)
    bool slideDiskHeldToFree = false;
    std::optional<sl::sliding::SlideHalfBuiltStop> slideHalfBuilt;
    // a start's search ran out of disk, or stopped at --slide-max-depth, and
    // was saved: the run stops there, and the same command carries it on
    bool slideSaved = false;
    // a start's search stopped at --slide-max-depth
    bool slideDepthStop = false;
    // Ctrl-C stopped a start's search (and what is saved of it: the line
    // after the reason), or came between two (no start searched after it)
    SlideInterrupt slideInterrupted = SlideInterrupt::None;
    std::string slideInterruptSaved;
    bool slideInterruptBetween = false;
    // the saved search could not be read back, and stays as it is
    bool slideUnread = false;
    // --slide-meeting-only: the starts whose search ended where its two ends met,
    // and the depths of the one with the fewest moves
    unsigned int slideMet = 0;
    unsigned int slideMetStart = 0;
    unsigned int slideMetGoal = 0;
    // the search that met was the relaxed puzzle's (--slide-relaxed); the
    // move the one with the fewest moves was carried on from as the relaxed
    // puzzle's (--slide-window-from-saved), 0 for none
    bool slideRelaxedMet = false;
    unsigned int slideCarriedMet = 0;
    // --slide-window-from-saved: the starts carried on from a saved search
    // that keeps every level, and why one could not be (nothing searched)
    unsigned int slideFromSaved = 0;
    // starts whose solution was found through the relaxed puzzle
    // (--slide-relaxed)
    unsigned int slideRelaxed = 0;
    std::string slideFromSavedRefused;
    std::atomic<unsigned long> seenAssemblies{0};
    // a take-apart gave up at the depth a disassembly may have: no count of
    // solutions is true then, so the run ends in that error
    std::atomic<bool> tooDeep{false};

    // What a take-apart found: counted and printed. From one thread at a
    // time, in the order the assemblies were found (the pool sees to that).
    const auto takenApart = [&](const sl::Assembly& assembly, const sl::TakeApartResult& r) {
      if (r.tooDeep) {
        tooDeep.store(true, std::memory_order_relaxed);
      }
      if (!r.separation) {
        return;
      }
      solutions++;
      if (o.json) {
        best.consider(r.separation->movesText());
        return;
      }
      if (o.printAssembly) {
        sl::cli::printAssembly(stdout, puzzle, problem, assembly);
      }
      if (!o.quiet || o.allProblems) {
        std::printf("level: %s\n", r.separation->movesText().c_str());
      }
      if (o.printDisassembly) {
        sl::cli::printSeparation(stdout, puzzle, problem, *r.separation, assembly,
                                 o.originalDrawings);
      }
    };
    // made before the ticker that reads it, and gone after it
    std::unique_ptr<sl::TakeApartPool> takeAparts;
    // a level the slide search under way makes in parts for the disk
    sl::sliding::SlidePartsProgress slideParts;
    if (pooled) {
      takeAparts = std::make_unique<sl::TakeApartPool>(
          puzzle, problem, poolOptions,
          [&](sl::TakeApartTask& t, sl::TakeApartResult& r) { takenApart(t.assembly, r); });
    }

    ProgressTicker ticker(o.progress, [&] {
      const unsigned long seen = seenAssemblies.load(std::memory_order_relaxed);
      std::fprintf(stderr, "%7.1f s  assembly %5.1f%%, %lu found", secondsSince(start),
                   100.0 * static_cast<double>(assembler->finished()), seen);
      // the take-apart under way: the first of them, with a pool
      std::optional<sl::DisassemblyProgress> shown;
      std::size_t running = 0;
      unsigned long long number = seen;
      if (takeAparts) {
        const std::vector<sl::DisassemblyProgress> all = takeAparts->progress();
        running = all.size();
        if (!all.empty()) {
          shown = all.front();
        }
        number = takeAparts->delivered() + 1;
      } else if (disassembler) {
        const sl::DisassemblyProgress dp = disassembler->progress();
        if (dp.active) {
          shown = dp;
        }
      }
      if (shown) {
        const sl::DisassemblyProgress& dp = *shown;
        std::fprintf(stderr, "  disassemble %llu: level %u: %llu/%llu, %llu positions", number,
                     dp.level, static_cast<unsigned long long>(dp.levelDone),
                     static_cast<unsigned long long>(dp.levelSize),
                     static_cast<unsigned long long>(dp.nodes));
        if (dp.pieces > 2) {
          std::fprintf(stderr, ", split %u/%u", dp.separations, dp.pieces - 1);
        }
        if (dp.threads > 1) {
          std::fprintf(stderr, ", %u threads", dp.threads);
        }
        if (running > 1) {
          std::fprintf(stderr, ", %zu take-aparts at once", running);
        }
      }
      if (const unsigned int parts = slideParts.parts.load(std::memory_order_acquire); parts != 0) {
        std::fprintf(
            stderr, "  [%s level %u in %u parts: the disk is tight, %.1f GB free]",
            slideParts.side.load(std::memory_order_relaxed) == 0 ? "start" : "goal",
            slideParts.level.load(std::memory_order_relaxed), parts,
            static_cast<double>(slideParts.freeBytes.load(std::memory_order_relaxed)) / 1e9);
      }
      std::fprintf(stderr, "\n");
    });

    const sl::RunEnd end = assembler->assemble(
        [&](const sl::Assembly& assembly) {
          assemblies++;
          seenAssemblies.store(assemblies, std::memory_order_relaxed);
          if (o.disassemble && sliding) {
            sl::sliding::SlideSearch search = slideSearch(o, slidePool.get(), slideGrid);
            search.partsTell = &slideParts;
            traceSlide(o, search);
            // Ctrl-C before this start's search: it is not begun, nor any
            // after it
            if (slideStops && SlideInterruptWatch::interrupted()) {
              slideInterrupted = SlideInterrupt::Now;
              slideInterruptBetween = true;
              return false;
            }
            SlideStartStops stops;
            stops.wire(search, problem.getSlideLevelMs());
            if (o.slideCarryCheck) {
              // what --slide-window-from-saved would make of the start's
              // saved search: told, nothing searched or written
              const sl::sliding::SlideCarryPlan plan =
                  sl::sliding::slideCarryPlan(puzzle, problem, assembly, search);
              if (o.json) {
                json.carryChecks.push_back(carryCheckJson(plan));
              } else {
                printCarryCheck(plan);
              }
              return true;
            }
            // (a Ctrl-C since the look above: as before the search)
            if (slideStops && !ctrlCWatch.searching(stops)) {
              slideInterrupted = SlideInterrupt::Now;
              slideInterruptBetween = true;
              return false;
            }
            const std::optional<sl::Separation> path =
                sl::sliding::findSlidePath(puzzle, problem, assembly, search);
            if (slideStops) {
              ctrlCWatch.searched();
            }
            // the saved search cut for the switch first (--slide-free-disk)
            if (!search.cutFrom.empty()) {
              if (o.json) {
                json.slideSwitchCut.push_back(cutJson(search));
              } else {
                printCut(search);
              }
            }
            // (a search the guard refused was made and deleted again: the
            // refusal says so, and nothing was carried on)
            if (!search.convertedFrom.empty() && !search.fromSavedRefused) {
              slideFromSaved++;
              const unsigned int cut = search.carriedFrom[0] + search.carriedFrom[1];
              // (kept as asked, or for the search made to delete once it
              // no longer needs it: the line "freed:" then)
              const char* left = o.slideKeepSaved
                                     ? "which is left as it is"
                                     : "which is deleted once this search no longer needs it";
              // (the later relaxed switch: from a search with the window)
              const std::string kept =
                  search.convertedWindow != 0
                      ? ", which kept only its newest " + std::to_string(search.convertedWindow) +
                            " levels at each end"
                      : std::string();
              if (!o.json && cut != 0) {
                std::printf("carried on as the relaxed puzzle's search with a window of %u "
                            "levels from move %u (the start end %u moves deep, the goal end %u) "
                            "of the saved search in %s%s, %s\n",
                            search.window, cut, search.carriedFrom[0], search.carriedFrom[1],
                            search.convertedFrom.c_str(), kept.c_str(), left);
              } else if (!o.json) {
                std::printf("carried on with a window of %u levels from the saved search in %s, "
                            "%s\n",
                            search.window, search.convertedFrom.c_str(), left);
              }
            }
            // the first level made at each end of a search carried on as the
            // relaxed puzzle's: what it found again in the levels taken along
            if (search.carriedFrom[0] + search.carriedFrom[1] != 0) {
              json.slideCarriedFrom = search.carriedFrom;
            }
            if (search.convertedWindow != 0 && !search.fromSavedRefused) {
              json.slideFromWindow = search.convertedWindow;
            }
            for (const sl::sliding::SlideWallRepeats& r : search.wallRepeats) {
              if (o.json) {
                json.slideWall.push_back(wallJson(r));
              } else {
                printWall(r);
              }
            }
            // a window whose oldest level is its edge (4 or more): a repeat
            // found there
            if (search.window >= sl::sliding::kSlideEdgeWindow) {
              if (json.slideEdgeWindow == 0 || search.windowEdgeRepeats > json.slideEdgeRepeats) {
                json.slideEdgeWindow = search.window;
                json.slideEdgeRepeats = search.windowEdgeRepeats;
              }
              if (!o.json && search.windowEdgeRepeats > 0) {
                printEdge(search.window, search.windowEdgeRepeats);
              }
            }
            // the saved search it was made from, deleted once it was no longer
            // needed (each end's first level made, or the path joined), or kept
            // and why
            if (search.freed) {
              if (o.json) {
                json.slideFreed.push_back(freedJson(*search.freed));
              } else {
                printFreed(*search.freed);
              }
            }
            if (search.fromSavedRefused) {
              // --slide-window-from-saved with nothing it can carry on:
              // nothing searched, nothing changed, and the run ends here
              slideFromSavedRefused = search.error;
              return false;
            }
            if (search.outcome == sl::sliding::SlideOutcome::Memory ||
                search.outcome == sl::sliding::SlideOutcome::Disk ||
                search.outcome == sl::sliding::SlideOutcome::Stopped) {
              slideStartsCut++;
            }
            // Ctrl-C stopped it: saved (as it can be), and no other start is
            // searched
            if (search.outcome == sl::sliding::SlideOutcome::Stopped &&
                stops.did() != SlideInterrupt::None) {
              slideInterrupted = stops.did();
              slideSaved = search.saved;
              const InterruptEnd said = interruptEnd(search);
              slideCutReason = said.reason;
              slideInterruptSaved = said.saved;
              return false;
            }
            // (nothing else stops a search here)
            if (search.outcome == sl::sliding::SlideOutcome::Stopped) {
              // stopped at its depth limit, as at a save point: saved, and
              // no other start is searched
              slideDepthStop = true;
              slideSaved = search.saved;
              slideCutReason = "The search reached its depth limit of " +
                               std::to_string(o.slideMaxDepth) + " moves.";
              return false;
            }
            if (search.outcome == sl::sliding::SlideOutcome::Memory) {
              slideMemoryCut = true;
            }
            // the ends met in a search that kept a window of levels and was
            // asked for the meeting alone (--slide-meeting-only): the start
            // slides to the goal, and there is no path to print
            if (search.outcome == sl::sliding::SlideOutcome::Met && search.meeting) {
              const sl::sliding::SlideMeeting& m = *search.meeting;
              if (slideMet == 0 || m.fromStart + m.fromGoal < slideMetStart + slideMetGoal) {
                slideMetStart = m.fromStart;
                slideMetGoal = m.fromGoal;
                slideCarriedMet = m.carriedFrom[0] + m.carriedFrom[1];
              }
              slideMet++;
              slideRelaxedMet = slideRelaxedMet || m.relaxed;
              if (!o.json && (!o.quiet || o.allProblems)) {
                printMet(m);
              }
            }
            if (search.outcome == sl::sliding::SlideOutcome::Disk) {
              slideCutReason = search.error;
              // the offload folder would let it go on (decision 0054): the
              // switches to carry it on with
              slideOffloadHint.clear();
              if (search.diskStop && search.diskStop->offloadHelps) {
                slideOffloadHint = o.slideOffloadDir.empty() ? "--slide-offload-dir DIR" : "";
                if (search.window != 0) {
                  slideOffloadHint += std::string(slideOffloadHint.empty() ? "" : " ") +
                                      "--slide-offload-when-full";
                }
              }
              slideFreeDisk.reset();
              slideFreeDiskRelaxed.reset();
              slideHalfBuilt.reset();
              slideDiskHeldToFree = search.diskHeldToFree;
              if (search.diskStop) {
                slideFreeDisk = search.diskStop->freeDisk;
                slideFreeDiskRelaxed = search.diskStop->freeDiskRelaxed;
                slideHalfBuilt = search.diskStop->halfBuilt;
              }
              if (search.saved || search.savedUnread) {
                // the search waits in its folder: no other start is searched
                slideSaved = true;
                slideUnread = search.savedUnread;
                return false;
              }
            }
            if (path) {
              // a start that slides to a picture counted before counts only
              // with fewer moves
              const std::string key = sl::sliding::finalPlacementKey(*path);
              const unsigned int moves = path->getMoves();
              bool countIt = true;
              const auto it = slideBestMoves.find(key);
              if (it == slideBestMoves.end()) {
                slideBestMoves.emplace(key, moves);
              } else if (moves < it->second) {
                it->second = moves;
              } else {
                countIt = false;
              }
              if (countIt) {
                solutions++;
                // a path of the board found through the relaxed puzzle
                // (--slide-relaxed): how far it may be from the fewest moves
                if (search.relaxedSearch) {
                  slideRelaxed++;
                  const unsigned int cut = search.carriedFrom[0] + search.carriedFrom[1];
                  if (!o.json && (!o.quiet || o.allProblems) && cut != 0 &&
                      search.relaxedMoves == 0) {
                    // its path broke the search's bound, and the saved
                    // search it was made from was not there to go back to:
                    // given with no bound told (SlideSearch::relaxedMoves)
                    std::printf("relaxed: carried on from move %u as the relaxed puzzle; its "
                                "path broke the bound the search's moves are held to, so nothing "
                                "is said of how near the fewest moves this path's %u are\n",
                                cut, search.addedMoves);
                  } else if (!o.json && (!o.quiet || o.allProblems) && cut != 0) {
                    // carried on as the relaxed puzzle's: the moves at its
                    // meeting are the board's least, not the relaxed
                    // puzzle's fewest
                    const std::string verdict =
                        search.addedMoves == 0
                            ? std::string("the fewest moves")
                            : "at most " + std::to_string(search.addedMoves) +
                                  " more than the fewest";
                    std::printf("relaxed: carried on from move %u as the relaxed puzzle; the "
                                "board's fewest moves are at least %u, and this path has %u: %s\n",
                                cut, search.relaxedMoves, search.relaxedMoves + search.addedMoves,
                                verdict.c_str());
                  } else if (!o.json && (!o.quiet || o.allProblems)) {
                    if (search.addedMoves == 0) {
                      std::printf("relaxed: %u moves in the relaxed puzzle, as many on the "
                                  "board: the fewest moves\n",
                                  search.relaxedMoves);
                    } else {
                      std::printf("relaxed: %u moves in the relaxed puzzle, %u more on the "
                                  "board: at most %u more than the fewest\n",
                                  search.relaxedMoves, search.addedMoves, search.addedMoves);
                    }
                  }
                }
                if (o.json) {
                  const std::string was = best.text;
                  best.consider(path->movesText());
                  // the solution "dotlevel" gives: its relaxed moves, if any
                  if (best.text != was) {
                    json.slideReplayed = search.relaxedSearch;
                    json.slideRelaxedMoves = search.relaxedMoves;
                    json.slideAddedMoves = search.addedMoves;
                  }
                } else {
                  if (o.printAssembly) {
                    sl::cli::printAssembly(stdout, puzzle, problem, assembly);
                  }
                  if (!o.quiet || o.allProblems) {
                    std::printf("level: %s\n", path->movesText().c_str());
                  }
                  if (o.printDisassembly) {
                    sl::cli::printSeparation(stdout, puzzle, problem, *path, assembly,
                                             o.originalDrawings);
                  }
                }
              }
            }
          } else if (takeAparts) {
            takeAparts->submit(assembly);
          } else if (disassembler) {
            takenApart(assembly, disassembler->disassemble(assembly));
          } else if (o.printAssembly && !o.disassemble) {
            sl::cli::printAssembly(stdout, puzzle, problem, assembly);
          }
          return !tooDeep.load(std::memory_order_relaxed);
        },
        search, assemblyStop.token());
    // Ctrl-C with no start's search under way stopped the assembly search
    // (or came as a start's search ended by itself): no start after it is
    // searched
    if (end == sl::RunEnd::Stopped && assemblyStop.stopRequested() &&
        slideInterrupted == SlideInterrupt::None) {
      slideInterrupted = SlideInterrupt::Now;
      slideInterruptBetween = true;
    }
    if (takeAparts) {
      // the search is over: every thread takes apart what is left
      takeAparts->finish();
    }
    ticker.stop();
    if (o.slideCarryCheck) {
      // told start by start: nothing was searched, so nothing more to say
      continue;
    }
    if (tooDeep.load()) {
      std::fprintf(stderr, "shapelogic_cli: %s\n", sl::Disassembler::tooDeepMessage().c_str());
      return kExitError;
    }
    if (!slideFromSavedRefused.empty()) {
      std::fprintf(stderr, "shapelogic_cli: --slide-window-from-saved: %s\n",
                   slideFromSavedRefused.c_str());
      return kExitError;
    }
    if (end != sl::RunEnd::Finished && !slideSaved && !slideDepthStop &&
        slideInterrupted == SlideInterrupt::None) {
      std::fprintf(stderr, "shapelogic_cli: the search stopped before its end\n");
      return kExitError;
    }

    const double seconds = secondsSince(start);
    if (o.json) {
      jsonAssemblies += assemblies;
      jsonSolutions += solutions;
      jsonSeconds += seconds;
      if (slideStartsCut > 0) {
        json.slideCut += slideStartsCut;
        json.slideReason = slideCutReason.empty()
                               ? "The search reached its memory limit."
                               : slideCutReason;
        json.slideSaved = json.slideSaved || slideSaved;
        if (!slideOffloadHint.empty()) {
          json.slideOffload = slideOffloadHint;
        }
        if (slideFreeDisk) {
          json.slideFreeDisk = freeDiskJson(slideFreeDisk, freeDiskSwitches(o, *slideFreeDisk, false));
        }
        if (slideFreeDiskRelaxed) {
          json.slideFreeDiskRelaxed =
              freeDiskJson(slideFreeDiskRelaxed, freeDiskSwitches(o, *slideFreeDiskRelaxed, true));
        }
      }
      if (slideMet > 0) {
        if (json.slideMet == 0 ||
            slideMetStart + slideMetGoal < json.slideMetStart + json.slideMetGoal) {
          json.slideMetStart = slideMetStart;
          json.slideMetGoal = slideMetGoal;
        }
        json.slideMet += slideMet;
        json.slideRelaxedMet = json.slideRelaxedMet || slideRelaxedMet;
      }
      json.slideFromSaved += slideFromSaved;
      json.slideRelaxed += slideRelaxed;
      if (slideInterrupted != SlideInterrupt::None) {
        json.slideInterrupted = interruptName(slideInterrupted);
      }
    } else {
      std::printf("%lu assemblies and %lu solutions found with %llu iterations in %.3f seconds",
                  assemblies, solutions,
                  static_cast<unsigned long long>(assembler->iterations()), seconds);
      if (o.newline) {
        std::printf("\n");
      }
      // whether "0 solutions" is proven, or the search gave up
      if (o.disassemble && sliding) {
        if (slideStartsCut > 0) {
          std::printf(
              "%u start layout(s) not searched completely: %s, so solutions may be missing%s\n",
              slideStartsCut,
              slideCutReason.empty()
                  ? "the search limit was reached"
                  : slideCutReason.substr(0, slideCutReason.size() - 1).c_str(),
              slideMemoryCut && !o.highMemory ? " (try --high-memory)" : "");
          if (slideUnread) {
            std::printf("nothing was searched: run the same command again to try the saved "
                        "search again, or add --restart to throw it away and start over\n");
          } else if (slideInterruptBetween) {
            std::printf("%s\n", kBetweenEnd);
          } else if (slideInterrupted != SlideInterrupt::None) {
            std::printf("%s\n", slideInterruptSaved.c_str());
          } else if (slideSaved && slideDepthStop) {
            std::printf("the search stopped there and is saved: run the same command with a "
                        "larger --slide-max-depth, or without it, to carry it on, or add "
                        "--restart to start over\n");
          } else if (slideSaved) {
            // (what helps is what held it: the free space, or the disk
            // space it may use)
            std::printf("the search stopped there and is saved: %s, then run the same command "
                        "again to carry it on, or add --restart to start over\n",
                        slideDiskHeldToFree
                            ? "free some disk space"
                            : "raise the disk space it may use (SHAPELOGIC_SLIDE_DISK_GB, "
                              "--slide-disk-gb or --slide-disk-percent)");
            // the move a pause cut short, made again in more passes
            if (slideHalfBuilt && slideHalfBuilt->fit.dropMakesRoom) {
              std::printf("or make move %llu again from its start, its work so far (%s) dropped, "
                          "which gives it the room: run the same command with "
                          "--slide-drop-half-built\n",
                          static_cast<unsigned long long>(slideHalfBuilt->move),
                          sl::sliding::bytesText(slideHalfBuilt->room.keptBytes).c_str());
            }
            if (!slideOffloadHint.empty()) {
              std::printf("or let it go on with its older levels in a folder on another disk "
                          "(slower): run the same command with %s\n",
                          slideOffloadHint.c_str());
            }
            // Free Disk and Continue: the switch to newest moves only
            for (const bool relaxed : {false, true}) {
              const std::optional<sl::sliding::SlideFreeDisk>& f =
                  relaxed ? slideFreeDiskRelaxed : slideFreeDisk;
              if (!f) {
                continue;
              }
              // (a full search's window of 4: its oldest level is the edge)
              const char* what =
                  relaxed ? "keeping only its newest moves from here as the relaxed puzzle (a "
                            "solution may have a few more moves than the fewest: the line "
                            "\"relaxed:\" says how many at most)"
                  : f->window >= sl::sliding::kSlideEdgeWindow
                      ? "keeping only its newest moves from here (Free Disk and Continue: the "
                        "same moves, the path found once the two ends meet, but a start with no "
                        "solution may never end; a line \"edge:\" says when a repeat reaches the "
                        "oldest level of its window)"
                      : "keeping only its newest moves from here (Free Disk and Continue: "
                        "the same moves, but a start with no solution may never end)";
              if (f->helps) {
                std::printf("or let it go on %s: run the same command with %s; it %s\n", what,
                            freeDiskSwitches(o, *f, relaxed).c_str(), freeDiskWords(*f).c_str());
              } else {
                std::printf("going on %s would not help either (%s): it %s\n", what,
                            freeDiskSwitches(o, *f, relaxed).c_str(), freeDiskWords(*f).c_str());
              }
            }
          }
        } else if (slideMet > 0) {
          // not "no solution": the goal is reached, the path is not made
          // (the relaxed puzzle's moves: the board's are no fewer)
          if (slideCarriedMet != 0) {
            std::printf("%u start layout(s) slide to the goal, in %u moves or more: the two "
                        "ends of the search carried on from move %u as the relaxed puzzle met "
                        "after %u%s, and the board's fewest moves are at least that. "
                        "--slide-meeting-only ends the search there, so no path is made\n",
                        slideMet, slideMetStart + slideMetGoal, slideCarriedMet,
                        slideMetStart + slideMetGoal, slideMet > 1 ? " at the fewest" : "");
          } else if (slideRelaxedMet) {
            std::printf("%u start layout(s) slide to the goal, in %u moves or more: the two "
                        "ends of the relaxed puzzle's search met after %u%s, and the board "
                        "takes no fewer. --slide-meeting-only ends the search there, so no "
                        "path is made\n",
                        slideMet, slideMetStart + slideMetGoal, slideMetStart + slideMetGoal,
                        slideMet > 1 ? " at the fewest" : "");
          } else {
            std::printf("%u start layout(s) slide to the goal, in %u moves%s: the two ends of "
                        "the search met. --slide-meeting-only ends the search there, so no path "
                        "is made\n",
                        slideMet, slideMetStart + slideMetGoal, slideMet > 1 ? " or more" : "");
          }
        } else if (slideInterruptBetween) {
          std::printf("%s\n", kBetweenEnd);
        } else if (solutions == 0 && assemblies > 0 && slideGrid > 1) {
          std::printf("no solution with optimized paths (a %d-cell grid); a full search may "
                      "find one\n",
                      slideGrid);
        } else if (solutions == 0 && assemblies > 0) {
          std::printf("every reachable arrangement was searched: no solution%s\n",
                      !o.nestedSlides     ? " (without --nested-slides)"
                      : !o.partialNested ? " (without --partial-nested)"
                                          : "");
        }
      }
    }
    // Ctrl-C stopped the solve: no other problem is solved
    if (slideInterrupted != SlideInterrupt::None) {
      break;
    }
  }

  if (o.json && o.slideCarryCheck) {
    // --slide-carry-check: what each start's saved search would be made into
    std::string all;
    for (const std::string& one : json.carryChecks) {
      all += (all.empty() ? "" : ",") + one;
    }
    std::printf("{\"carryCheck\":[%s]}\n", all.c_str());
    return kExitOk;
  }
  if (o.json) {
    std::printf("{\"assemblies\":%lu,\"solutions\":%lu", jsonAssemblies, jsonSolutions);
    if (best.has) {
      std::printf(",\"dotlevel\":\"%s\",\"level\":%d,\"totalmoves\":%d", best.text.c_str(),
                  best.stats.level, best.stats.totalmoves);
      if (o.rotations) {
        std::printf(",\"moves\":%d,\"rotations\":%d", best.stats.moves, best.stats.rotations);
      }
    } else {
      std::printf(",\"dotlevel\":null,\"level\":null,\"totalmoves\":null");
      if (o.rotations) {
        std::printf(",\"moves\":null,\"rotations\":null");
      }
    }
    // only when a search stopped short: burrTxt's object otherwise
    if (json.slideCut > 0) {
      std::printf(",\"cut\":%u,\"reason\":\"%s\",\"saved\":%s", json.slideCut,
                  jsonText(json.slideReason).c_str(), json.slideSaved ? "true" : "false");
      // the switches that would let it go on with an offload folder (decision 0054)
      if (!json.slideOffload.empty()) {
        std::printf(",\"offload\":\"%s\"", jsonText(json.slideOffload).c_str());
      }
      // what Free Disk and Continue would do, with its switches
      if (!json.slideFreeDisk.empty()) {
        std::printf(",\"freeDisk\":%s", json.slideFreeDisk.c_str());
      }
      if (!json.slideFreeDiskRelaxed.empty()) {
        std::printf(",\"freeDiskRelaxed\":%s", json.slideFreeDiskRelaxed.c_str());
      }
    }
    // only when Ctrl-C stopped a sliding solve: at the end of the move under
    // way, or at once
    if (!json.slideInterrupted.empty()) {
      std::printf(",\"interrupted\":\"%s\"", json.slideInterrupted.c_str());
    }
    // only when a search with --slide-meeting-only met: the fewest moves, by
    // end; "relaxed" only when they are the relaxed puzzle's (--slide-relaxed),
    // which the board's are no fewer than
    if (json.slideMet > 0) {
      std::printf(",\"met\":{\"starts\":%u,\"moves\":%u,\"fromStart\":%u,\"fromGoal\":%u%s}",
                  json.slideMet, json.slideMetStart + json.slideMetGoal, json.slideMetStart,
                  json.slideMetGoal, json.slideRelaxedMet ? ",\"relaxed\":true" : "");
    }
    // only when a start was carried on from a saved search that keeps every level
    if (json.slideFromSaved > 0) {
      std::printf(",\"fromSaved\":%u", json.slideFromSaved);
    }
    // only of a search carried on as the relaxed puzzle's: its cuts, and
    // what the first level made at each end this run found again in the
    // levels taken along
    if (json.slideCarriedFrom[0] + json.slideCarriedFrom[1] != 0) {
      std::printf(",\"carriedFrom\":[%u,%u]", json.slideCarriedFrom[0], json.slideCarriedFrom[1]);
    }
    // only of one carried on from a search with the window as the relaxed puzzle's
    if (json.slideFromWindow != 0) {
      std::printf(",\"fromWindow\":%u", json.slideFromWindow);
    }
    // only of a search with a window of 4 levels or more: its edge count
    if (json.slideEdgeWindow != 0) {
      std::printf(",\"windowEdge\":{\"window\":%u,\"repeats\":%llu}", json.slideEdgeWindow,
                  static_cast<unsigned long long>(json.slideEdgeRepeats));
    }
    if (!json.slideWall.empty()) {
      std::string all;
      for (const std::string& one : json.slideWall) {
        all += (all.empty() ? "" : ",") + one;
      }
      std::printf(",\"wall\":[%s]", all.c_str());
    }
    // only when the saved search a switch was made from was cut for it
    // (--slide-free-disk)
    if (!json.slideSwitchCut.empty()) {
      std::string all;
      for (const std::string& one : json.slideSwitchCut) {
        all += (all.empty() ? "" : ",") + one;
      }
      std::printf(",\"switchCut\":[%s]", all.c_str());
    }
    // only when a search deleted the saved search it was made from, or kept
    // what it found in its place
    if (!json.slideFreed.empty()) {
      std::string all;
      for (const std::string& one : json.slideFreed) {
        all += (all.empty() ? "" : ",") + one;
      }
      std::printf(",\"freed\":[%s]", all.c_str());
    }
    // only when a solution was found through the relaxed puzzle
    // (--slide-relaxed): how many, and of the one "dotlevel" gives the
    // relaxed puzzle's moves and how many more it has on the board
    if (json.slideRelaxed > 0) {
      std::printf(",\"relaxed\":%u", json.slideRelaxed);
    }
    if (json.slideReplayed) {
      std::printf(",\"relaxedMoves\":%u,\"addedMoves\":%u", json.slideRelaxedMoves,
                  json.slideAddedMoves);
    }
    std::printf(",\"solvetime\":%.3f}\n", jsonSeconds);
  }
  return kExitOk;
}

// -x of a sliding puzzle: each saved start searched to the goal again.
int retakeSliding(const Options& o, const sl::Puzzle& puzzle) {
  sl::ThreadPool pool(o.threads > 0 ? o.threads : sl::hardwareThreads());
  const ProblemRange range = problemRange(o, puzzle);
  for (unsigned int pr = range.first; pr < range.last; pr++) {
    const sl::Problem& problem = puzzle.getProblem(pr);
    sl::FileLock searchLock;
    if (!lockSearches(searchLock, sl::sliding::solveLockPath(puzzle, problem,
                                                              slidingOptions(o).workDir))) {
      return kExitError;
    }
    for (unsigned int sol = 0; sol < problem.getNumberOfSavedSolutions(); sol++) {
      const sl::Assembly& assembly = problem.getSavedSolution(sol).getAssembly();
      sl::sliding::SlideSearch search =
          slideSearch(o, &pool, sl::sliding::searchGrid(puzzle, problem, slidingOptions(o)));
      traceSlide(o, search);
      const std::optional<sl::Separation> path =
          sl::sliding::findSlidePath(puzzle, problem, assembly, search);
      if (!path) {
        // the ends met in a search asked for the meeting alone: no path
        if (search.outcome == sl::sliding::SlideOutcome::Met && search.meeting && !o.quiet) {
          printMet(*search.meeting);
        }
        continue;
      }
      if (o.printAssembly) {
        sl::cli::printAssembly(stdout, puzzle, problem, assembly);
      }
      if (!o.quiet) {
        std::printf("level: %u\n", path->getMoves());
      }
      if (o.printDisassembly) {
        sl::cli::printSeparation(stdout, puzzle, problem, *path, assembly, o.originalDrawings);
      }
    }
  }
  return kExitOk;
}

// -x of a stacking puzzle: a problem with saved solutions searched again.
int retakeStacking(const Options& o, const sl::Puzzle& puzzle) {
  const ProblemRange range = problemRange(o, puzzle);
  for (unsigned int pr = range.first; pr < range.last; pr++) {
    const sl::Problem& problem = puzzle.getProblem(pr);
    if (problem.getNumberOfSavedSolutions() == 0) {
      continue;
    }
    const std::optional<sl::Separation> path = sl::stacking::findStackPath(puzzle, problem);
    if (path) {
      if (!o.quiet) {
        std::printf("level: %u\n", sl::stacking::logicalMoves(*path));
      }
      if (o.printDisassembly) {
        printStackPlan(*path, puzzle, problem);
      }
    }
  }
  return kExitOk;
}

// -x: take the saved solutions apart again and print what comes apart.
int retakeMode(const Options& o, sl::Puzzle& puzzle) {
  if (sl::sliding::isSliding(puzzle)) {
    return retakeSliding(o, puzzle);
  }
  if (sl::stacking::isStacking(puzzle)) {
    return retakeStacking(o, puzzle);
  }
  // grids without a take-apart have nothing to show (the original failed)
  if (!sl::Disassembler::canDisassemble(puzzle)) {
    return kExitOk;
  }
  sl::ThreadPool pool(o.threads > 0 ? o.threads : sl::hardwareThreads());
  const ProblemRange range = problemRange(o, puzzle);
  for (unsigned int pr = range.first; pr < range.last; pr++) {
    const sl::Problem& problem = puzzle.getProblem(pr);
    sl::Disassembler disassembler(puzzle, problem, takeApartOptions(o, &pool));
    for (unsigned int sol = 0; sol < problem.getNumberOfSavedSolutions(); sol++) {
      const sl::Assembly& assembly = problem.getSavedSolution(sol).getAssembly();
      const sl::TakeApartResult r = disassembler.disassemble(assembly);
      if (r.tooDeep) {
        std::fprintf(stderr, "shapelogic_cli: %s\n", sl::Disassembler::tooDeepMessage().c_str());
        return kExitError;
      }
      if (!r.separation) {
        continue;
      }
      if (o.printAssembly) {
        sl::cli::printAssembly(stdout, puzzle, problem, assembly);
      }
      if (!o.quiet) {
        std::printf("level: %u\n", r.separation->getMoves());
      }
      if (o.printDisassembly) {
        sl::cli::printSeparation(stdout, puzzle, problem, *r.separation, assembly,
                                 o.originalDrawings);
      }
    }
  }
  return kExitOk;
}

// --save of a stacking puzzle: the GUI's Solve as a SolveSession runs it
// (burrTxt2 had no stacking solver): a saved Panex search carried on unless
// --restart, Ctrl-C pausing it (it saves itself), the solved puzzle written
// to the file with the solver's note on stdout.
int saveStacking(const Options& o, sl::Puzzle& puzzle) {
  if (!o.quiet) {
    std::printf("outputting into %s\n", o.saveTo);
  }
  sl::SolveOptions so;
  so.disassemble = o.disassemble;
  so.justCount = o.countOnly;
  so.threads = o.threads;
  so.stacking = stackingOptions(o);

  int exitCode = kExitOk;
  const ProblemRange range = problemRange(o, puzzle);
  for (unsigned int pr = range.first; pr < range.last; pr++) {
    sl::Problem& problem = puzzle.getProblem(pr);
    const bool saved = !sl::panex::savedSearch(puzzle, problem, so.stacking.workDir).empty();
    if (!o.restart && !saved && problem.getSolveState() == sl::ProblemState::Solved) {
      std::printf("problem %u (%s) is already solved: %llu assemblies, %llu solutions\n", pr,
                  problem.getName().c_str(),
                  static_cast<unsigned long long>(problem.getNumAssemblies()),
                  static_cast<unsigned long long>(problem.getNumSolutions()));
      std::printf("use --restart to solve it again\n");
      continue;
    }
    sl::SolveSession session(puzzle, problem, so);
    const InterruptStops ctrlC(nullptr);
    if (const sl::Result<void> r = o.restart ? session.start() : session.resume(); !r) {
      std::printf("Could not start Solver\n");
      std::fprintf(stderr, "shapelogic_cli: %s\n", r.error().message.c_str());
      exitCode = kExitError;
      continue;
    }
    while (sl::isActive(session.state())) {
      if (gInterrupted.load()) {
        session.pause();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    session.wait();
    if (session.state() == sl::SolveState::Error) {
      std::printf("error in solver\n");
      if (const auto f = session.failure()) {
        std::fprintf(stderr, "shapelogic_cli: %s\n", f->message.c_str());
        if (cannotRestore(f->assembler)) {
          std::fprintf(stderr, "shapelogic_cli: add --restart to solve it from the beginning\n");
        }
      }
      exitCode = kExitError;
    } else if (!o.quiet) {
      std::printf("problem %u: %llu assemblies and %llu solutions found in %.3f seconds\n", pr,
                  static_cast<unsigned long long>(problem.getNumAssemblies()),
                  static_cast<unsigned long long>(problem.getNumSolutions()),
                  static_cast<double>(problem.getUsedMs()) / 1000.0);
      if (const std::string note = session.note(); !note.empty()) {
        std::printf("%s\n", note.c_str());
      }
    }
  }

  if (const sl::Result<void> written = sl::io::savePuzzle(puzzle, o.saveTo, fileWrite()); !written) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", written.error().message.c_str());
    return kExitUsage;
  }
  return exitCode;
}

// --save: burrTxt2's solve, as the GUI runs it (a SolveSession: reduce, a
// paused solve carried on, the solutions sorted by moves and limited), and
// the solved puzzle written to a file.
int saveMode(const Options& o, sl::Puzzle& puzzle) {
  const unsigned int caps = puzzle.getGridType().getCapabilities();
  if ((caps & sl::kCapAssemble) == 0) {
    std::printf("Sorry, this space grid doesn't have an assembler (yet)\n");
    return kExitUsage;
  }
  // a sliding puzzle's -d is the slide search (burrTxt2 refused it, its grid
  // having no take-apart; the solve thread it ran solved it)
  if (o.disassemble && !sl::Disassembler::canDisassemble(puzzle) &&
      !sl::sliding::isSliding(puzzle)) {
    if (puzzle.tray()) {
      // a Tilted Square puzzle: the session would refuse it (as the app's
      // Solver stays on Assemble Only)
      std::printf("%s\ndrop -d to just assemble the puzzle\n",
                  sl::Disassembler::kNoTakeApartOnTray);
    } else {
      std::printf(
          "Sorry, this space grid doesn't have a disassembler (yet)\n"
          "drop -d to just assemble the puzzle\n");
    }
    return kExitUsage;
  }
  if (!o.quiet) {
    std::printf("outputting into %s\n", o.saveTo);
  }

  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    puzzle.getShape(i).initHotspot();
  }

  sl::SolveOptions so;  // reduce, sorted by moves: burrTxt2's
  so.solver = o.solver;
  so.matrix.keepMirrors = o.keepMirrors;
  so.matrix.keepRotations = o.keepRotations;
  so.matrix.strictColors = o.strictColors;
  so.matrix.variableHoleColumns = o.holeColumns;
  so.disassemble = o.disassemble;
  so.checkRotations = o.rotations;
  so.justCount = o.countOnly;
  so.dropDisassemblies = o.dropDisassemblies;
  so.solutionLimit = o.solutionLimit.value_or(sl::cli::kDefaultSolutionLimit);
  so.threads = o.threads;
  setSearchSwitches(o, so.search);
  so.takeApart = takeApartOptions(o, nullptr);
  so.sliding = slidingOptions(o);

  int exitCode = kExitOk;
  const ProblemRange range = problemRange(o, puzzle);
  for (unsigned int pr = range.first; pr < range.last; pr++) {
    sl::Problem& problem = puzzle.getProblem(pr);
    if (o.restart) {
      problem.removeAllSolutions();
    }
    // without --restart a solve carries on where an earlier one paused
    if (!sl::canStartSolving(problem)) {
      std::printf("problem %u (%s) ", pr, problem.getName().c_str());
      if (problem.getSolveState() == sl::ProblemState::Solved) {
        std::printf("is already solved: %llu assemblies, %llu solutions\n",
                    static_cast<unsigned long long>(problem.getNumAssemblies()),
                    static_cast<unsigned long long>(problem.getNumSolutions()));
      } else {
        std::printf("has no state to continue from\n");
      }
      std::printf("use --restart to solve it again\n");
      continue;
    }

    // what the app refuses before a solve, in its words
    if (const sl::Result<void> refused = sl::app::solveRefusal(puzzle, problem); !refused) {
      std::printf("Could not start Solver\n");
      std::fprintf(stderr, "shapelogic_cli: %s\n", refused.error().message.c_str());
      exitCode = kExitError;
      continue;
    }
    so.flipPieces = o.flip.value_or(sl::storedFlipPieces(problem));
    sl::SolveSession session(puzzle, problem, so);
    if (const sl::Result<void> r = session.resume(); !r) {
      std::printf("Could not start Solver\n");
      std::fprintf(stderr, "shapelogic_cli: %s\n", r.error().message.c_str());
      exitCode = kExitError;
      continue;
    }
    {
      // what the GUI's Solver tab shows, a line a second
      ProgressTicker ticker(o.progress, [&session] {
        const sl::SolveProgress pg = session.progress();
        if (!sl::isActive(session.state())) {
          return;
        }
        std::fprintf(stderr, "%7.1f s  %5.1f%%  %s", static_cast<double>(pg.elapsedMs) / 1000.0,
                     100.0 * static_cast<double>(pg.overall), pg.activity().c_str());
        if (pg.stage == sl::SolveStage::Prepare) {
          std::fprintf(stderr, "  [%llu placements]",
                       static_cast<unsigned long long>(pg.prepare.placements));
        }
        if (pg.stage == sl::SolveStage::Reduce) {
          const sl::PrepareProgress& r = pg.prepare;
          std::fprintf(stderr, "  [%s %u: %llu/%llu, %llu removed, %llu left]",
                       r.pass == 0 ? "sweep" : "pass", r.pass,
                       static_cast<unsigned long long>(r.done),
                       static_cast<unsigned long long>(r.total),
                       static_cast<unsigned long long>(r.removed),
                       static_cast<unsigned long long>(r.placements));
        }
        if (pg.stage == sl::SolveStage::Assemble) {
          std::fprintf(stderr, "  [assembly %.1f%%, %llu found]",
                       100.0 * static_cast<double>(pg.assemblyFraction),
                       static_cast<unsigned long long>(pg.assemblies));
        }
        // a level the disk has the slide search make in parts, and why
        if (pg.slideParts != 0) {
          std::fprintf(stderr, "  [%s level %u in %u parts: the disk is tight, %.1f GB free]",
                       pg.slidePartsSide == 0 ? "start" : "goal", pg.slidePartsLevel,
                       pg.slideParts, static_cast<double>(pg.slidePartsFreeBytes) / 1e9);
        }
        if (pg.secondsLeft >= 0) {
          std::fprintf(stderr, "  about %.0f s left", pg.secondsLeft);
        }
        std::fprintf(stderr, "\n");
      });
      session.wait();
    }

    if (session.state() == sl::SolveState::Error) {
      std::printf("error in solver\n");
      if (const auto f = session.failure()) {
        std::fprintf(stderr, "shapelogic_cli: %s\n", f->message.c_str());
        if (cannotRestore(f->assembler)) {
          std::fprintf(stderr, "shapelogic_cli: add --restart to solve it from the beginning\n");
        }
      }
      exitCode = kExitError;
    } else if (!o.quiet) {
      session.readProblem([pr](const sl::Problem& p) {
        if (p.numAssembliesKnown() && p.numSolutionsKnown() && p.usedTimeKnown()) {
          std::printf("problem %u: %llu assemblies and %llu solutions found in %.3f seconds\n",
                      pr, static_cast<unsigned long long>(p.getNumAssemblies()),
                      static_cast<unsigned long long>(p.getNumSolutions()),
                      static_cast<double>(p.getUsedMs()) / 1000.0);
        }
      });
    }
  }

  if (const sl::Result<void> saved = sl::io::savePuzzle(puzzle, o.saveTo, fileWrite()); !saved) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", saved.error().message.c_str());
    return kExitUsage;
  }
  return exitCode;
}

// Whether --out names `input`: the same file by its path, or by what it is
// (a path that cannot be made canonical, an input in a folder that cannot
// be read, is compared by neither: reading it says why).
bool outIsInput(const char* out, const char* input) {
  namespace fs = std::filesystem;
  std::error_code outError;
  std::error_code inError;
  std::error_code sameError;
  const fs::path outPath = fs::weakly_canonical(out, outError);
  const fs::path inPath = fs::weakly_canonical(input, inError);
  return (!outError && !inError && outPath == inPath) || fs::equivalent(out, input, sameError);
}

// A puzzle file opened as the app opens it; none, with the reason on
// stderr, when it cannot be read.
std::optional<sl::app::Document> openDocument(const char* path) {
  sl::Result<sl::app::Document> d = sl::app::Document::open(path);
  if (!d) {
    std::fprintf(stderr, "shapelogic_cli: could not read \"%s\": %s\n", path,
                 d.error().message.c_str());
    return std::nullopt;
  }
  return std::move(*d);
}

// --merge: the list of what differs between the file (A) and B, the dry
// run of a merge of B into A with the choices the options make, and with
// --out the merge itself, written there. A and B are only read.
int mergeMode(const Options& o) {
  namespace fs = std::filesystem;
  // never onto either input
  if (o.outFile != nullptr) {
    for (const char* input : {o.file, o.mergeFrom}) {
      if (outIsInput(o.outFile, input)) {
        std::fprintf(stderr,
                     "shapelogic_cli: --out names \"%s\", which is merged: the inputs are only "
                     "read, so write the merged puzzle to another file\n",
                     input);
        return kExitUsage;
      }
    }
  }
  std::optional<sl::app::Document> a = openDocument(o.file);
  if (!a) {
    return kExitUsage;
  }
  std::optional<sl::app::Document> b = openDocument(o.mergeFrom);
  if (!b) {
    return kExitUsage;
  }
  const std::string nameA = fs::path(o.file).filename().string();
  const std::string nameB = fs::path(o.mergeFrom).filename().string();
  sl::Result<sl::app::MergePlan> plan = sl::app::mergePlan(*a, *b, nameB);
  if (!plan) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", plan.error().message.c_str());
    return kExitError;
  }
  if (plan->refusal) {
    if (o.json) {
      std::fputs(sl::cli::mergeReportJson(*plan, nullptr, nullptr).c_str(), stdout);
    }
    std::fprintf(stderr, "shapelogic_cli: %s\n", plan->refusal->c_str());
    return kExitError;
  }

  // the choices: the defaults, B's version of what differs with --prefer
  // b, and --solutions for the solutions of the problems both have
  using sl::app::MergeChoice;
  sl::app::MergeChoices choices;
  choices.keepUnrecognizedA = o.keepUnrecognizedA;
  choices.keepUnrecognizedB = o.keepUnrecognizedB;
  const auto allows = [](const sl::app::MergeItem& item, MergeChoice c) {
    return std::ranges::find(item.choices, c) != item.choices.end();
  };
  for (const sl::app::MergeItem& item : plan->items) {
    if (item.section == sl::app::MergeSection::Solutions) {
      if (o.mergeSolutions != nullptr) {
        // of a problem whose solutions only B has: added (union, b) or
        // left out (a)
        const std::string_view s = o.mergeSolutions;
        const MergeChoice c = s == "a" ? MergeChoice::KeepA
                              : s == "b" ? MergeChoice::TakeB
                                         : MergeChoice::Union;
        const MergeChoice onlyB = s == "a" ? MergeChoice::Skip : MergeChoice::Add;
        if (allows(item, c)) {
          choices.byItem[item.key] = c;
        } else if (allows(item, onlyB)) {
          choices.byItem[item.key] = onlyB;
        }
      }
    } else if (o.preferB && item.status == sl::app::MergeStatus::Different &&
               allows(item, MergeChoice::TakeB)) {
      choices.byItem[item.key] = MergeChoice::TakeB;
    }
  }
  sl::Result<sl::app::MergePreview> preview = sl::app::mergePreview(*plan, choices);
  if (!preview) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", preview.error().message.c_str());
    return kExitError;
  }
  if (o.outFile == nullptr) {
    std::fputs((o.json ? sl::cli::mergeReportJson(*plan, &*preview, nullptr)
                       : sl::cli::mergeReportText(*plan, *preview, nameA, choices, o.showUnrecognized))
                   .c_str(),
               stdout);
    return kExitOk;
  }

  // every choice there is to make, as the dry run resolved it (what a
  // taken item needs comes with it): the merge refuses one the needs
  // overrule
  sl::app::MergeChoices resolved;
  // a new file: the parts' uids made one even where nothing else changes
  resolved.reconcileAlone = true;
  resolved.keepUnrecognizedA = choices.keepUnrecognizedA;
  resolved.keepUnrecognizedB = choices.keepUnrecognizedB;
  for (const sl::app::MergeItem& item : plan->items) {
    if (!item.choices.empty()) {
      resolved.byItem[item.key] = preview->resolved.at(item.key);
    }
  }
  sl::Result<sl::app::MergeOutcome> done = a->applyMerge(*b, *plan, resolved);
  if (!done) {
    std::fprintf(stderr, "shapelogic_cli: the merge was refused: %s\n",
                 done.error().message.c_str());
    return kExitError;
  }
  if (const auto saved = a->save(o.outFile); !saved) {
    std::fprintf(stderr, "shapelogic_cli: could not write \"%s\": %s\n", o.outFile,
                 saved.error().message.c_str());
    return kExitError;
  }
  if (o.json) {
    std::fputs(sl::cli::mergeReportJson(*plan, &*preview, &*done).c_str(), stdout);
    return kExitOk;
  }
  std::string text = sl::cli::mergeReportText(*plan, *preview, nameA, choices, o.showUnrecognized);
  for (const std::string& note : done->notes) {
    text += note + "\n";
  }
  if (done->notMerged != 0) {
    text += std::to_string(done->notMerged) + " solution" + (done->notMerged == 1 ? "" : "s") +
            " of " + nameB + " could not be placed on this puzzle's pieces and " +
            (done->notMerged == 1 ? "was" : "were") + " left out.\n";
  }
  text += "Written to " + fs::path(o.outFile).filename().string() + ".\n";
  std::fputs(text.c_str(), stdout);
  return kExitOk;
}

// --swaps: the groups of the problem's saved solutions that are one another
// with a few similar pieces changing places (app::findSwaps, in the saved
// order), each group's first kept, and why each other one goes; with --out
// the file written without them, as the Solver tab's "Remove swaps of …"
// leaves it (the run's counts stay). The file is only read.
int swapsMode(const Options& o) {
  if (o.outFile != nullptr && outIsInput(o.outFile, o.file)) {
    std::fprintf(stderr,
                 "shapelogic_cli: --out names \"%s\", which is only read: write the puzzle "
                 "without the swaps to another file\n",
                 o.file);
    return kExitUsage;
  }
  std::optional<sl::app::Document> doc = openDocument(o.file);
  if (!doc) {
    return kExitUsage;
  }
  const sl::Puzzle& puzzle = doc->puzzle();
  if (const PuzzleKind kind = puzzleKind(puzzle); kind != PuzzleKind::Brick) {
    std::fprintf(stderr,
                 "shapelogic_cli: --swaps is for brick puzzles, whose solutions are layouts; "
                 "this is a %s puzzle\n",
                 kindName(kind));
    return kExitUsage;
  }
  if (o.problem >= puzzle.getNumberOfProblems()) {
    std::fprintf(stderr, "shapelogic_cli: there is no problem %u; the file has %u (numbered from 0)\n",
                 o.problem, puzzle.getNumberOfProblems());
    return kExitUsage;
  }
  std::string report;
  sl::Result<sl::app::SwapGroups> found =
      doc->readProblem(o.problem, [&](const sl::Problem& problem) {
        sl::Result<sl::app::SwapGroups> groups = sl::app::findSwaps(puzzle, problem, o.swapsLimit);
        if (groups) {
          report = o.json ? sl::cli::swapsReportJson(puzzle, problem, *groups)
                          : sl::cli::swapsReportText(puzzle, problem, *groups, o.swapsLimit);
        }
        return groups;
      });
  if (!found) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", found.error().message.c_str());
    return kExitError;
  }
  if (o.outFile != nullptr) {
    // the groups just found, on the list as it is: the step removes each
    // group's all but first (none: nothing changes, and the file is written
    // as it was read)
    sl::app::SwapsToDelete swaps;
    swaps.found = &*found;
    if (const auto removed = doc->deleteSolutions(
            doc->problemIds().at(o.problem),
            o.swapsLimit == 2 ? sl::app::SolutionsToDelete::Swaps2 : sl::app::SolutionsToDelete::Swaps3,
            0, swaps);
        !removed) {
      std::fprintf(stderr, "shapelogic_cli: %s\n", removed.error().message.c_str());
      return kExitError;
    }
    if (const auto saved = doc->save(o.outFile); !saved) {
      std::fprintf(stderr, "shapelogic_cli: could not write \"%s\": %s\n", o.outFile,
                   saved.error().message.c_str());
      return kExitError;
    }
    if (!o.json) {
      report += "Written to " + std::filesystem::path(o.outFile).filename().string() + ".\n";
    }
  }
  std::fputs(report.c_str(), stdout);
  return kExitOk;
}

// Everything main does: the arguments, the puzzle file, the mode they ask for.
int run(int argc, char** argv) {
  Options o;
  if (const std::optional<int> code = sl::cli::parseArgs(argc, argv, o)) {
    return *code;
  }
  if (const std::string err = diskEnvironmentError(); !err.empty()) {
    std::fprintf(stderr, "shapelogic_cli: %s\n", err.c_str());
    return kExitUsage;
  }
  // a slide search reads many level files at once
  (void)sl::raiseOpenFileLimit(4096);
  if (o.mergeFrom != nullptr) {
    return mergeMode(o);
  }
  if (o.swapsLimit != 0) {
    return swapsMode(o);
  }

  sl::Result<sl::Puzzle> loaded = sl::io::loadPuzzle(o.file);
  if (!loaded) {
    if (loaded.error().code == sl::Errc::IoError) {
      std::printf("could not open input file \"%s\"\n", o.file);
    } else {
      std::fprintf(stderr, "shapelogic_cli: could not read \"%s\": %s\n", o.file,
                   loaded.error().message.c_str());
    }
    return kExitUsage;
  }
  sl::Puzzle& puzzle = *loaded;

  const PuzzleKind kind = puzzleKind(puzzle);
  if ((o.verticalMoves || o.anyOrientation || o.optimizedPaths || o.slideGrid > 1 ||
       o.slideMaxDepth > 0 || o.slideWindow > 0 || o.slideWindowFromSaved || o.slideRanked ||
       o.slideRelaxed || o.slidePartsAsked || o.slideMemoryMb != 0 || o.slideEfficiency ||
       o.slideWallExtra != 1 || o.slideStorageAsked() || o.slideFiles || o.slideCarryCheck ||
       o.slideKeepSaved || o.slideFreeDisk || o.slideRelaxedFromWindow ||
       o.slideDropHalfBuilt) &&
      kind != PuzzleKind::Sliding) {
    std::fprintf(stderr, "shapelogic_cli: %s is for sliding puzzles; this is a %s puzzle\n",
                 o.verticalMoves       ? "--vertical-moves"
                 : o.anyOrientation    ? "--any-orientation"
                 : o.optimizedPaths    ? "--optimized-paths"
                 : o.slideGrid > 1     ? "--slide-grid"
                 : o.slideMaxDepth > 0 ? "--slide-max-depth"
                 : o.slideWindow > 0   ? "--slide-window"
                 : o.slideRanked       ? "--slide-ranked"
                 : o.slideRelaxed      ? "--slide-relaxed"
                 : o.slidePartsAsked   ? "--slide-parts"
                 : o.slideWallExtra != 1 ? "--slide-wall-extra"
                 : o.slideMemoryMb != 0 ? "--slide-memory-mb"
                 : o.slideEfficiency    ? "--slide-efficiency"
                 : o.slideFiles         ? "--slide-files"
                 : o.slideCarryCheck    ? "--slide-carry-check"
                 : o.slideKeepSaved     ? "--slide-keep-saved"
                 : o.slideFreeDisk      ? "--slide-free-disk"
                 : o.slideRelaxedFromWindow ? "--slide-relaxed-from-window"
                 : o.slideDropHalfBuilt ? "--slide-drop-half-built"
                 : o.slideStorageAsked() ? (o.slideOffloadDir.empty() ? "--slide-disk-gb" : "--slide-offload-dir")
                                       : "--slide-window-from-saved",
                 kindName(kind));
    return kExitUsage;
  }
  // The offload folder's limits and switches are of an offload folder.
  if (o.slideOffloadDir.empty() &&
      (o.slideOffloadMaxGB > 0 || o.slideOffloadMaxPercent > 0 || o.slideOffloadMinFreeGB > 0 ||
       o.slideOffloadMbps > 0 || o.slideOffloadReadMbps > 0 || o.slideOffloadLatencyMs > 0 ||
       o.slideOffloadWhenFull || o.slideOffloadSameDisk)) {
    std::fputs("shapelogic_cli: --slide-offload-max-gb, --slide-offload-max-percent, "
               "--slide-offload-min-free-gb, --slide-offload-when-full, --slide-offload-mbps, "
               "--slide-offload-read-mbps, --slide-offload-latency-ms and "
               "--slide-offload-same-disk need --slide-offload-dir\n",
               stderr);
    return kExitUsage;
  }
  // It carries a saved search on with a window of levels: it needs the
  // window, and --restart would throw that saved search away first.
  if (o.slideWindowFromSaved && ((o.slideWindow == 0 && !o.slideEfficiency) || o.restart)) {
    std::fputs(!o.restart
                   ? "shapelogic_cli: --slide-window-from-saved needs --slide-window N or "
                     "--slide-efficiency: it carries a saved search on with a window of N "
                     "levels\n"
                   : "shapelogic_cli: --slide-window-from-saved carries a saved search on, and "
                     "--restart throws the saved searches away: give one of them\n",
               stderr);
    return kExitUsage;
  }
  // It keeps the saved search a search with a window is made from: of a
  // search with a window only.
  if (o.slideKeepSaved && o.slideWindow == 0 && !o.slideEfficiency) {
    std::fputs("shapelogic_cli: --slide-keep-saved needs --slide-window N or --slide-efficiency: "
               "it keeps the saved search a search with a window of levels is made from\n",
               stderr);
    return kExitUsage;
  }
  // Free Disk and Continue deletes what the switch never reads of the saved
  // search before the switch: of that switch only, and not where the saved
  // search is to be kept.
  if (o.slideFreeDisk && (!o.slideWindowFromSaved || o.slideKeepSaved)) {
    std::fputs(!o.slideWindowFromSaved
                   ? "shapelogic_cli: --slide-free-disk needs --slide-window-from-saved: it frees "
                     "the disk for the switch from a saved search that keeps every level\n"
                   : "shapelogic_cli: --slide-free-disk deletes part of the saved search, and "
                     "--slide-keep-saved keeps it: give one of them\n",
               stderr);
    return kExitUsage;
  }
  // The later relaxed switch: of the switch from a saved search, into the
  // relaxed puzzle's search.
  if (o.slideRelaxedFromWindow &&
      ((!o.slideWindowFromSaved && !o.slideCarryCheck) || (!o.slideRelaxed && !o.slideEfficiency))) {
    std::fputs(!o.slideWindowFromSaved && !o.slideCarryCheck
                   ? "shapelogic_cli: --slide-relaxed-from-window needs --slide-window-from-saved "
                     "(or --slide-carry-check): it carries a saved search with the window on as "
                     "the relaxed puzzle's\n"
                   : "shapelogic_cli: --slide-relaxed-from-window needs --slide-relaxed or "
                     "--slide-efficiency: it carries a saved search on as the relaxed puzzle's\n",
               stderr);
    return kExitUsage;
  }
  // It drops what a pause kept of a saved search's move as the search is
  // carried on: not where the saved searches are thrown away, nor where
  // nothing is written.
  if (o.slideDropHalfBuilt && (o.restart || o.slideCarryCheck)) {
    std::fputs(o.restart
                   ? "shapelogic_cli: --slide-drop-half-built drops the half-built move of a "
                     "saved search it carries on, and --restart throws the saved searches away: "
                     "give one of them\n"
                   : "shapelogic_cli: --slide-carry-check writes nothing, and "
                     "--slide-drop-half-built deletes: give one of them\n",
               stderr);
    return kExitUsage;
  }
  // It tells what --slide-window-from-saved would do: the window is needed
  // as for that, and nothing that writes may come with it.
  if (o.slideCarryCheck &&
      ((o.slideWindow == 0 && !o.slideEfficiency) || o.restart || o.saveTo != nullptr)) {
    std::fputs(o.slideWindow == 0 && !o.slideEfficiency
                   ? "shapelogic_cli: --slide-carry-check needs --slide-window N or "
                     "--slide-efficiency: it tells what --slide-window-from-saved would make of "
                     "a saved search\n"
                   : "shapelogic_cli: --slide-carry-check writes nothing, and --restart and "
                     "--save do: give one of them\n",
               stderr);
    return kExitUsage;
  }
  // A window of two levels has none to look the repeats of the moves that
  // cannot be made backwards up in: with nested slides a start that cannot
  // reach the goal may then go round them for ever (decision 0033's board
  // does), and the search cannot tell. Only with a depth limit to end it.
  if (o.slideWindow == 2 && o.nestedSlides && !o.slideOneEnd && o.slideMaxDepth == 0) {
    std::fputs("shapelogic_cli: --slide-window 2 with --nested-slides needs --slide-max-depth: "
               "a window of 2 looks no repeat up, so a start that cannot reach the goal may "
               "never end (a window of 3 or more looks them up)\n",
               stderr);
    return kExitUsage;
  }
  if (o.nestedSlides && kind != PuzzleKind::Sliding) {
    std::fprintf(stderr, "shapelogic_cli: %s is for sliding puzzles; this is a %s puzzle\n",
                 o.partialNested ? "--partial-nested" : "--nested-slides", kindName(kind));
    return kExitUsage;
  }
  if (o.highMemory && kind == PuzzleKind::Brick) {
    std::fprintf(stderr,
                 "shapelogic_cli: --high-memory is for sliding and stacking puzzles; this is a %s puzzle\n",
                 kindName(kind));
    return kExitUsage;
  }
  if (o.flip.has_value() && !puzzle.tray()) {
    std::fputs("shapelogic_cli: --flip is for Tilted Square puzzles (a brick puzzle with a tray)\n",
               stderr);
    return kExitUsage;
  }
  if ((o.rotations || o.strictColors) && kind != PuzzleKind::Brick) {
    std::fprintf(stderr, "shapelogic_cli: -R and -C are for brick puzzles; this is a %s puzzle\n",
                 kindName(kind));
    return kExitUsage;
  }
  if (o.solverName != nullptr && !pickSolver(kind, o.solverName, o)) {
    return kExitUsage;
  }
  // a stacking or sliding puzzle's --restart throws its saved searches
  // away (burrTxt's for stacking); a brick puzzle's goes with --save
  // (burrTxt2's)
  if (o.restart && o.saveTo == nullptr && kind == PuzzleKind::Brick) {
    std::fputs(
        "shapelogic_cli: --restart, --limit, --count-only, --keep-mirrors, --keep-rotations and\n"
        "    --drop-disassemblies go with --save\n",
        stderr);
    return kExitUsage;
  }

  if (o.ask != Ask::None) {
    return askMode(o, puzzle);
  }

  if (!o.allProblems && o.problem >= puzzle.getNumberOfProblems()) {
    std::fprintf(stderr, "shapelogic_cli: there is no problem %u; the file has %u (numbered from 0)\n",
                 o.problem, puzzle.getNumberOfProblems());
    return kExitUsage;
  }
  if (o.saveTo != nullptr) {
    return kind == PuzzleKind::Stacking ? saveStacking(o, puzzle) : saveMode(o, puzzle);
  }
  if (!o.assemble) {
    return retakeMode(o, puzzle);
  }
  return solveMode(o, puzzle);
}

}  // namespace

// An exception that gets here is a broken invariant (an SL_ASSERT), most
// likely one a damaged file's numbers broke after it was read, or no
// memory for what it asks: said in a line, with the exit code of a solve
// that failed, where the program used to abort (cleanup item 16.2).
int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "shapelogic_cli: internal error: %s\n", e.what());
  } catch (...) {
    std::fputs("shapelogic_cli: internal error\n", stderr);
  }
  return kExitError;
}
