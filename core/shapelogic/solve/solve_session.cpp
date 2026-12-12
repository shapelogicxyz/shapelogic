// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from src/lib/solvethread.cpp (solveThread_c: run, runStacking,
// processDisassembly, the assembly callback with its sliding branch,
// slidingSummary, trimSavedSolutions, the progress snapshot and the
// statistics; its take-apart queue and workers are take_apart_pool.cpp's)
// and from the original GUI: Solve, Prepare, Continue and Abort, with their
// stacking branches (src/gui/mainwindow_solve.cpp), recordSearchStats
// (src/gui/mainwindow.cpp).
#include "shapelogic/solve/solve_session.h"

#include "shapelogic/base/assert.h"
#include "shapelogic/base/system.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/solve/assembler_1.h"
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/solve_session_internal.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <new>
#include <stdexcept>
#include <system_error>

namespace sl {

namespace session_detail {

// 357913941 -> "357,913,941", for counts shown to the user.
std::string withCommas(std::uint64_t n) {
  std::string digits = std::to_string(n);
  std::string out;
  for (std::size_t i = 0; i < digits.size(); ++i) {
    if (i > 0 && (digits.size() - i) % 3 == 0) {
      out += ',';
    }
    out += digits[i];
  }
  return out;
}

// Whether other solves' searches share the memory with this run's at the
// moment (decision 0028): its own lease is one of the holders.
bool sharedNow(const SolveOptions& o) {
  return o.memoryShare && o.memoryShare->holders() > 1;
}

// The note's words for a search that stopped at its share of the memory.
std::string sharedMemoryWords(const SolveOptions& o) {
  return "Other solves running at the same time share the Search memory: press Continue once "
         "they have finished" +
         (o.settingsPlace.empty() ? std::string(".")
                                  : ", or give it more in " + o.settingsPlace + ".");
}

// 45000 -> "45 s", 5520000 -> "1 h 32 min": a span of time for the log.
std::string spanWords(std::uint64_t ms) {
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
  return withCommas(seconds / 3600) + " h" +
         (minutes != 0 ? " " + std::to_string(minutes) + " min" : std::string());
}

}  // namespace session_detail

using namespace session_detail;

namespace {

std::int64_t nowNs() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

std::uint64_t msSince(std::int64_t originNs) {
  const std::int64_t ns = nowNs() - originNs;
  return ns > 0 ? static_cast<std::uint64_t>(ns / 1000000) : 0;
}

// The take-apart's threads (chooseDisasmWorkerCount): the number asked
// for, none held back; else takeApartThreads()'s: with a thread limit a
// worker for every thread of it, of which the take-apart's share
// (splitThreads) works while the search runs beside them; without one
// every core less two (for the search and the caller), at most 16, so that
// a large machine does not run dozens of take-aparts at once.
TakeApartThreads chooseWorkers(const SolveOptions& o, unsigned int budget) {
  TakeApartThreads t = takeApartThreads(o.threads, budget);
  if (o.takeApartWorkers > 0) {
    t.workers = std::min(o.takeApartWorkers, kMaxTakeApartWorkers);
    t.beside = t.workers;
  }
  return t;
}

// Whether the matrix `a` has just built for `problem` holds one assembly at
// the most: every part has exactly as many placements as pieces, so there
// is nothing to choose. Asked before the search begins (the counts are the
// matrix's as it stands).
bool holdsOneAssemblyAtMost(const Assembler& a, const Problem& problem) {
  if (!a.piecePlacementSupported()) {
    return false;
  }
  unsigned int piece = 0;
  for (unsigned int part = 0; part < problem.getNumberOfParts(); part++) {
    const unsigned int pieces = problem.getPartMaximum(part);
    if (problem.getPartMinimum(part) != pieces) {
      return false;
    }
    for (unsigned int i = 0; i < pieces; i++, piece++) {
      if (a.piecePlacementCount(piece) != pieces) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

std::vector<std::uint64_t> trayPlaneTurns(const Puzzle& puzzle, const Problem& problem) {
  // the turns whose matrix keeps z: the quarter turns about the layers' axis
  const Voxel& tray = problem.resultShape(puzzle);
  const Symmetries& sym = puzzle.getGridType().getSymmetries();
  std::uint64_t turns = 0;
  for (unsigned int t = 0; t < std::min(64U, sym.getNumTransformations()); t++) {
    double m[9] = {};
    tray.getTransformMatrix(t, m);
    if (m[8] == 1.0) {
      turns |= std::uint64_t{1} << t;
    }
  }
  return std::vector<std::uint64_t>(problem.getNumberOfParts(), turns);
}

bool storedFlipPieces(const Problem& problem) {
  const auto& stored = problem.getSolverOptions();
  const auto flip = stored.find("flipPieces");
  return flip == stored.end() || flip->second != "0";
}

bool storedOtherTilts(const Problem& problem) {
  const auto& stored = problem.getSolverOptions();
  const auto tilts = stored.find("otherTilts");
  return tilts == stored.end() || tilts->second != "0";
}

SolveSetup solveSetup(const Puzzle& puzzle, const Problem& problem, MatrixOptions base,
                      SolverType solver, const SetupFlags& flags) {
  SolveSetup setup{std::move(base), solver};
  MatrixOptions& m = setup.matrix;
  if (sliding::isSliding(puzzle)) {
    // A sliding start is judged against a fixed goal, so a rotated or
    // mirrored start is a different start, not a duplicate: every one is
    // kept (the solve thread's constructor and run). The sliding menu
    // lists its own solvers: the assembler is Classic's.
    setup.solver = SolverType::Classic;
    m.keepMirrors = true;
    m.keepRotations = true;
    m.completeRotations = false;
    // the start marks hold the pieces to their starts; the older model (a
    // tray and a goal map in piece colors) is matched strictly instead
    const bool marks = sliding::usesStartMarks(puzzle, problem);
    m.strictColors = !marks;
    m.startLocks = marks;
    if (marks) {
      m.freeStarts = sliding::freeStartParts(puzzle, problem);
    }
    // a piece slides without turning, so it starts as drawn (or, unplaced,
    // as the options allow)
    m.partTransforms = sliding::partTransforms(puzzle, problem, flags.anyOrientation,
                                               flags.mirroredOrientations);
  } else if (puzzle.tray() && !flags.flipPieces.value_or(storedFlipPieces(problem))) {
    // a tilted tray's pieces are not turned over
    m.partTransforms = trayPlaneTurns(puzzle, problem);
  }
  return setup;
}

SolveSession::SolveSession(Puzzle& puzzle, Problem& problem, SolveOptions options)
    : puzzle_(puzzle),
      problem_(problem),
      options_(std::move(options)),
      sliding_(sliding::isSliding(puzzle)),
      stacking_(stacking::isStacking(puzzle)) {}

// a mutex that cannot be locked is a broken invariant: the program ends on it:
// NOLINTNEXTLINE(bugprone-exception-escape)
SolveSession::~SolveSession() {
  pause();
  const std::lock_guard<std::mutex> control(controlMutex_);
  joinRunner();
}

Result<void> SolveSession::setOptions(const SolveOptions& options) {
  const std::lock_guard<std::mutex> control(controlMutex_);
  if (isActive(state_.load())) {
    return fail(Errc::InvalidState, "the problem is being solved");
  }
  options_ = options;
  return {};
}

Result<void> SolveSession::start() { return launch(Mode::Start); }

Result<void> SolveSession::prepare() { return launch(Mode::Prepare); }

Result<void> SolveSession::resume() { return launch(Mode::Resume); }

// Nobody sleeps on a stop: the searches and the take-aparts look at the
// token, and a submit() that waits for room gets it as the take-aparts,
// stopped, come back at once (TakeApartPool).
void SolveSession::requestStop(const StopSource& source, StopKind kind) { source.request(kind); }

void SolveSession::pause(PauseReason why) {
  // (before the request, so that the run it stops reads them)
  if (why == PauseReason::Shutdown) {
    pauseWhy_.store(why, std::memory_order_release);
  }
  std::int64_t none = 0;
  pauseAskedNs_.compare_exchange_strong(none, nowNs(), std::memory_order_acq_rel);
  StopSource s;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    s = runStop_;
  }
  requestStop(s, StopKind::Pause);
}

void SolveSession::dropMove() {
  StopSource s;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    s = runDrop_;
  }
  // (any kind: the search only asks whether it is requested)
  requestStop(s, StopKind::Pause);
}

// The wish is kept here and nowhere else until the level ends: the search
// has no flag of its own, and its save point's token, once asked for, is
// never reset (decision 0004), so it is asked for only by the search's own
// thread at the level's end (onSlideLevelEnd). The state is looked at and
// the wish changed under the run lock, under which a run's start clears it
// (resetRun): a call that came as a run ended leaves nothing for the next.
Result<void> SolveSession::pauseAtLevelEnd(bool on) {
  if (!sliding_ || stacking_) {
    return fail(Errc::Unsupported, "only a sliding search can pause at the end of its level");
  }
  using LevelEnd = SlideRun::LevelEnd;
  const std::lock_guard<std::mutex> lock(runMutex_);
  if (!isActive(state_.load())) {
    return fail(Errc::InvalidState, "the problem is not being solved");
  }
  if (!on) {
    // taken back while the level has not ended; once it has, the run is
    // pausing there and stays so
    LevelEnd asked = LevelEnd::Asked;
    slide_.levelEnd.compare_exchange_strong(asked, LevelEnd::None, std::memory_order_acq_rel);
    return {};
  }
  if (slide_.levelEnd.load(std::memory_order_acquire) != LevelEnd::None) {
    return {};
  }
  if (!canWaitLocked()) {
    return fail(Errc::Unsupported,
                "the search cannot wait for the end of its level now: it is not making a level "
                "that it could stop and save itself after");
  }
  slide_.levelEnd.store(LevelEnd::Asked, std::memory_order_release);
  return {};
}

bool SolveSession::canWaitAtLevelEnd() const {
  const std::lock_guard<std::mutex> lock(runMutex_);
  return canWaitLocked();
}

bool SolveSession::canWaitLocked() const {
  return sliding_ && !stacking_ && isActive(state_.load()) &&
         slide_.levelEnds.load(std::memory_order_acquire) && !runStop_.stopRequested() &&
         slide_.levelEnd.load(std::memory_order_acquire) != SlideRun::LevelEnd::Taken;
}

std::optional<std::uint64_t> SolveSession::savePointEstimateLocked(SolveState st) const {
  // A save point stops the assembly search at once (each task left
  // exactly) and waits for what it handed over to be taken apart: the
  // take-aparts under way and those waiting (the run drains them, its own
  // token not stopped). A run that only assembles is there at once.
  // A sliding run that searches its starts is stopped at a save point by
  // its slide search, at the end of a move: no estimate of that here.
  if (stacking_ || slideSearches(runOptions_) ||
      (st != SolveState::Assembling && st != SolveState::Draining) || runStop_.stopRequested()) {
    return std::nullopt;
  }
  // (a sliding run that does not search hands nothing to take-aparts)
  if (!runOptions_.disassemble || sliding_) {
    return 0;
  }
  if (!takeApartsOfRun_ || !takeAparts_) {
    return std::nullopt;
  }
  // the mean is the solve's: of this run's take-aparts and its earlier runs'
  TakeApartTimes times = takeAparts_->times();
  times.finished += earlierTakeAparts_;
  times.finishedNs += earlierTakeApartNs_;
  return drainEstimateMs(times);
}

SaveCopy::NoSavePoint noSavePointWhy(bool preparing, bool asked,
                                     std::optional<std::uint64_t> estimateMs) {
  using Why = SaveCopy::NoSavePoint;
  if (preparing) {
    return Why::Preparing;
  }
  if (asked) {
    return Why::Overran;
  }
  if (!estimateMs) {
    return Why::Unknown;
  }
  return *estimateMs >= kBriefSavePointMs ? Why::Long : Why::None;
}

void SolveSession::pauseAtSavePoint() {
  const SolveState st = state_.load();
  if (stacking_ || (st != SolveState::Assembling && st != SolveState::Draining)) {
    return;
  }
  StopSource s;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    s = assemblyStop_;
  }
  s.request(StopKind::Pause);
}

void SolveSession::abort() {
  StopSource s;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    s = runStop_;
  }
  requestStop(s, StopKind::Abort);

  const std::lock_guard<std::mutex> control(controlMutex_);
  joinRunner();
  // The run's search was carried on in Efficiency mode from a saved search
  // that keeps every level, and the run ended on this abort as after a
  // pause (endRun): only the search with a window is thrown away.
  if (slide_.abortKept.exchange(false, std::memory_order_acq_rel)) {
    abortKeptFull();
    return;
  }
  // A run that ended on its own before it saw the request ends Paused,
  // Finished or Error: it is thrown away all the same.
  slide_.carry.clear();
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    slideFreed_.reset();
  }
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    problem_.removeAllSolutions();
  }
  dropAssembler();
  // a stacking search saves itself as it stops: that goes too (cb_BtnAbort);
  // so do the saved slide searches of a sliding problem's starts
  // (not while another solve of the problem works in them: decision 0035)
  FileLock lock;
  if (lockSearches(lock) != SearchesLock::Busy) {
    if (stacking_) {
      panex::discardSaved(puzzle_, problem_, options_.stacking.workDir);
    }
    if (sliding_) {
      sliding::discardSaved(puzzle_, problem_, options_.sliding.workDir);
    }
  }
  if (state_.load() != SolveState::Idle) {
    state_.advance(SolveState::Idle);
  }
}

void SolveSession::wait() {
  const std::lock_guard<std::mutex> control(controlMutex_);
  joinRunner();
}

void SolveSession::joinRunner() {
  if (runner_.joinable()) {
    runner_.join();
  }
}

void SolveSession::dropAssembler() {
  std::unique_ptr<Assembler> old;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    if (published_ != nullptr) {
      lastFinished_.store(published_->finished(), std::memory_order_relaxed);
      published_ = nullptr;
    }
    old = std::move(assembler_);
  }
}

void SolveSession::publishAssembler(Assembler* assembler) {
  const std::lock_guard<std::mutex> lock(runMutex_);
  if (assembler == nullptr && published_ != nullptr) {
    lastFinished_.store(published_->finished(), std::memory_order_relaxed);
  }
  published_ = assembler;
}

Result<void> SolveSession::launch(Mode mode) {
  const std::lock_guard<std::mutex> control(controlMutex_);
  if (isActive(state_.load())) {
    return fail(Errc::InvalidState, "the problem is being solved");
  }
  joinRunner();

  // One solve of a problem at a time in its search folders (decision
  // 0035), found out before anything of an earlier solve is dropped. The
  // lock is the session's until the run it starts ends; a launch that is
  // refused further down lets it go.
  const SearchesLock searches = lockSearches(searchLock_);
  if (searches == SearchesLock::Busy) {
    return fail(Errc::IoError, std::string(kSolvedElsewhere));
  }
  // (read with the state, before the run's thread starts; Ours also where
  // the lock could not be taken, since the run writes the folders anyway)
  searchesOurs_.store(searches == SearchesLock::Ours, std::memory_order_release);
  struct LetGo {
    FileLock& lock;
    bool armed = true;
    ~LetGo() {
      if (armed) {
        lock.release();
      }
    }
  } letGo{searchLock_};

  if (stacking_) {
    Result<void> launched = launchStacking(mode);
    letGo.armed = !launched.has_value();
    return launched;
  }

  // what the original GUI checked before it made the solve thread
  const GridType& grid = puzzle_.getGridType();
  if ((grid.getCapabilities() & kCapAssemble) == 0) {
    return fail(Errc::Unsupported, "this space grid doesn't have an assembler");
  }
  // a sliding puzzle's "take apart" is the slide search
  if (options_.disassemble && !sliding_ && !Disassembler::canDisassemble(puzzle_)) {
    if (puzzle_.tray()) {
      return fail(Errc::Unsupported,
                  std::string(Disassembler::kNoTakeApartOnTray) + " Turn off disassembly.");
    }
    return fail(Errc::Unsupported,
                "this space grid doesn't have a disassembler: turn off disassembly");
  }
  if (!problem_.resultValid()) {
    return fail(Errc::InvalidArgument, "a result shape must be defined");
  }
  if (problem_.getNumberOfPieces() == 0) {
    return fail(Errc::InvalidArgument, "the problem has no pieces");
  }

  // how this run's matrix is built: the rules every program that solves
  // shares (solveSetup)
  SolveOptions o = options_;
  {
    SolveSetup setup = solveSetup(
        puzzle_, problem_, std::move(o.matrix), o.solver,
        SetupFlags{o.sliding.anyOrientation, o.sliding.mirroredOrientations, o.flipPieces});
    o.matrix = std::move(setup.matrix);
    o.solver = setup.solver;
  }

  SolveState st = state_.load();
  if (mode == Mode::Resume && st == SolveState::Finished) {
    return fail(Errc::InvalidState, "the problem is solved: start() solves it again");
  }
  // What the launch drops of earlier solving is kept whole, moved aside, for
  // a file saved while the run has nothing of its own to give (saveCopy).
  std::unique_ptr<Problem> before;
  if (mode != Mode::Resume) {
    // Solve and Prepare start afresh
    dropEarlierSolve(before);
    dropAssembler();
    // so the saved searches of the problem's starts go too: one left here
    // would be carried on by the search of its start, as it was begun
    if (sliding_) {
      sliding::discardSaved(puzzle_, problem_, options_.sliding.workDir);
    }
  }
  if (st == SolveState::Finished || st == SolveState::Error) {
    state_.advance(SolveState::Idle);
    st = SolveState::Idle;
  }


  // The search to carry on with (the problem's assembler in the original).
  // A matrix bakes the color rule in: made with the other one, or unknown
  // (a saved position does not say), the solve starts over.
  bool reuse = false;
  if (assembler_ && problem_.getSolveState() == ProblemState::Solving) {
    if (assembler_->usesStrictColors() == o.matrix.strictColors &&
        assembler_->usesStartLocks() == o.matrix.startLocks &&
        assembler_->freeStarts() == o.matrix.freeStarts &&
        assembler_->partTransforms() == o.matrix.partTransforms) {
      reuse = true;
      // this run's mirror and rotation filter (the solve thread set it on
      // the problem's assembler before every run)
      assembler_->applySolutionFilterFlags(o.matrix.keepMirrors, o.matrix.keepRotations,
                                           o.matrix.completeRotations);
    } else {
      dropEarlierSolve(before);
      dropAssembler();
    }
  } else {
    dropAssembler();
    if (o.matrix.strictColors) {
      dropEarlierSolve(before);
    }
  }
  if (!reuse && !canStartSolving(problem_)) {
    return fail(Errc::InvalidState,
                "the problem has no solve to carry on (solved, edited, or saved without its "
                "position): start() solves it again");
  }
  // an assembler is only kept across a pause
  SL_ASSERT(!reuse || st == SolveState::Paused);

  // Nothing can refuse the run any more. What a file saved while it runs
  // holds of the problem, until the run has something newer: the problem as
  // it is found here, before the run writes anything (saveCopy).
  keepSaveStart(std::move(before));

  // What a sliding run sets up first (the solve thread did it as it began):
  // the problem's maximum of holes, once nothing can refuse the run any
  // more. It writes this run's problem and no shape, so the runs of other
  // problems go on beside it.
  if (sliding_) {
    prepareSlideRun(o);
  }

  Plan plan;
  plan.options = o;
  plan.prepare = !reuse;
  plan.prepareOnly = mode == Mode::Prepare;

  resetRun(o, plan);
  // Solve and Prepare start the solve anew: the times of its take-aparts so
  // far say nothing of the ones to come (a Continue keeps them, for the
  // save point's estimate: savePointEstimateLocked)
  if (mode != Mode::Resume) {
    const std::lock_guard<std::mutex> lock(runMutex_);
    earlierTakeAparts_ = 0;
    earlierTakeApartNs_ = 0;
    takeApartsOfSolve_ = false;
  }
  if (o.justCount) {
    action_ = o.disassemble ? Action::CountSolutions : Action::CountAssemblies;
  } else {
    action_ = o.disassemble ? Action::SaveSolutions : Action::SaveAssemblies;
  }
  resetSlideRun(mode);

  // The first move is made here, before the thread exists, so that the
  // caller sees an active state as soon as this returns.
  state_.advance(reuse ? SolveState::Assembling : SolveState::Preparing);
  letGo.armed = false;
  runner_ = std::thread([this, plan = std::move(plan)] { run(plan); });
  return {};
}

void SolveSession::resetRun(const SolveOptions& o, Plan& plan) {
  // a new run: its own stop, nothing carried over from the last one
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    runStop_ = StopSource();
    assemblyStop_ = runStop_.child();
    runDrop_ = StopSource();
    runOptions_ = o;
    plan.assemblyToken = assemblyStop_.token();
    // the take-aparts there are now are the last run's (startWorkers)
    takeApartsOfRun_ = false;
    // no pause wished for the end of a level: a run's own (pauseAtLevelEnd)
    slide_.levelEnd.store(SlideRun::LevelEnd::None, std::memory_order_release);
  }
  slide_.levelEnds.store(false, std::memory_order_release);
  // (a save asked of the last run's search is not this one's)
  slide_.saveSoon.store(false, std::memory_order_release);
  pausedAtLevelEnd_.store(false, std::memory_order_relaxed);
  pauseWhy_.store(PauseReason::Asked, std::memory_order_release);
  pauseAskedNs_.store(0, std::memory_order_release);
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    failure_.reset();
    note_.clear();
    folderFailure_.reset();
  }
  memoryShared_ = false;
  searchDepth_.store(0, std::memory_order_relaxed);
  searchTraced_.store(0, std::memory_order_relaxed);
  // the slide search clears its clock only once resume() returns, so a
  // resume that threw left it set
  slide_.pickingUpSince.store(0, std::memory_order_relaxed);
  atSavePoint_.store(false, std::memory_order_relaxed);
  // none until the assembler starts (a stacking run has none)
  assemblerThreads_.store(0, std::memory_order_relaxed);
  workerCount_.store(0, std::memory_order_relaxed);
  pending_.store(0, std::memory_order_relaxed);
  peakPending_.store(0, std::memory_order_relaxed);
  completed_.store(0, std::memory_order_relaxed);
  disasmMsTotal_.store(0, std::memory_order_relaxed);
  inseparable_.store(0, std::memory_order_relaxed);
  prepareMs_.store(0, std::memory_order_relaxed);
  reduceMs_.store(0, std::memory_order_relaxed);
  assemblyMs_.store(0, std::memory_order_relaxed);
  drainMs_.store(0, std::memory_order_relaxed);
  phase_.store(Phase::None, std::memory_order_relaxed);
  progressShown_.store(0, std::memory_order_relaxed);
  // the last solve's assembler is gone; this run's has done nothing yet
  lastFinished_.store(0, std::memory_order_relaxed);
  runOriginNs_.store(nowNs(), std::memory_order_relaxed);
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    runTimeAdded_ = false;
  }
}

// ---- the run -----------------------------------------------------------------------

void SolveSession::run(const Plan& plan) {
  // The save copy of the run's start goes as the run's thread ends, the
  // state having said that the run is over (a save then writes the problem
  // itself): what it kept of an earlier solve is freed, outside the lock.
  struct LetGo {
    SolveSession& s;
    ~LetGo() {
      std::unique_ptr<SaveStart> old;
      std::vector<PendingAssembly> waited;
      std::vector<Assembly> found;
      const std::lock_guard<std::mutex> lock(s.resultsMutex_);
      old = std::move(s.saveStart_);
      s.saveSerial_++;
      waited.swap(s.waiting_);
      s.waitingAt_ = 0;
      s.slide_.idle = false;
      found.swap(s.slide_.found);
      s.slide_.current.reset();
    }
  } letGo{*this};
  // a picture of the last run is not one of this run's
  sample_.discard();
  if (stacking_) {
    try {
      runStacking(plan);
    } catch (...) {
      failRun(std::current_exception());
    }
    return;
  }
  try {
    // The matrix places the pieces by their hotspots and the take-apart
    // reads the shapes as they are: reset before the matrix, as burrTxt and
    // burrTxt2 do (the solve thread reset them after it, and a shape with
    // its hotspot elsewhere was taken apart where it was not placed), and
    // on every run, as the solve thread did (a matrix kept across a pause
    // was made with them reset). Before the disassemblers are made: a
    // hotspot change clears the caches they warm, so only a hotspot that
    // is not where initHotspot() puts it is reset (warming them again on
    // every run made each run slow to start; on the sphere grid that place
    // is the sphere nearest the origin, not the origin).
    for (unsigned int i = 0; i < puzzle_.getNumberOfShapes(); i++) {
      Voxel& shape = puzzle_.getShape(i);
      if (!shape.hasInitialHotspot()) {
        shape.initHotspot();
      }
    }
    if (plan.prepare && !prepareSearch(plan)) {
      return;
    }
    if (plan.prepareOnly) {
      {
        const std::lock_guard<std::mutex> lock(resultsMutex_);
        storePosition(problem_, *assembler_);
      }
      leave(SolveState::Paused);
      return;
    }
    assembleAndTakeApart(plan);
  } catch (...) {
    failRun(std::current_exception());
  }
}

bool SolveSession::prepareSearch(const Plan& plan) {
  const SolveOptions& o = plan.options;

  beginPhase(Phase::Prepare);

  std::unique_ptr<Assembler> a = makeAssembler(puzzle_, problem_, o.solver);
  const AssemblerKind kind = chooseAssembler(problem_, o.solver);

  // others read its progress while it is made; it is withdrawn before it
  // can go, however this ends
  struct Withdraw {
    SolveSession& s;
    bool armed = true;
    ~Withdraw() {
      if (armed) {
        s.publishAssembler(nullptr);
      }
    }
  } withdraw{*this};
  publishAssembler(a.get());

  // A position saved on a matrix whose variable voxels are hole columns
  // names that matrix's rows: it is carried on on such a one (decision 0048).
  MatrixOptions matrix = o.matrix;
  if (kind == AssemblerKind::Assembler1) {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    if (problem_.getSolveState() == ProblemState::Solving &&
        !problem_.getAssemblerState().empty()) {
      matrix.variableHoleColumns =
          matrix.variableHoleColumns ||
          Assembler1::positionKeepsHoleColumns(problem_.getAssemblerState());
    }
  }

  // The run's token: Pause and Abort end the build where it is (cleanup
  // item 18.3: they waited for it, and so did every call behind them). A
  // build that was stopped is the stop below, never a failure.
  const AssemblerError err = a->createMatrix(matrix, runToken());
  endPhase(prepareMs_);
  const bool built = err != AssemblerError::Stopped;
  SL_ASSERT_MSG(built || runStopRequested(), "a matrix build stopped without a stop request");
  if (!built) {
    addLog(LogLevel::Debug, "The preparation was stopped while the placements were looked for (" +
                                withCommas(a->prepareProgress().placements) + " found by then).");
  }
  if (built && err != AssemblerError::None) {
    {
      const std::lock_guard<std::mutex> lock(failureMutex_);
      failure_ = SolveFailure{err, a->errorParam(), std::string(errorMessage(err)), {}, 0};
    }
    leave(SolveState::Error);
    return false;
  }

  if (built && !runStopRequested() && o.reduce) {
    beginPhase(Phase::Reduce);
    (void)a->reduce(runToken());
    endPhase(reduceMs_);
  }
  // (the matrix as built, before a position is restored on it)
  oneAssemblyAtMost_ = built && sliding_ && holdsOneAssemblyAtMost(*a, problem_);

  if (!built || runStopRequested()) {
    // the new search is not kept: the next run prepares again
    if (runStopKind() == StopKind::Abort) {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      dropRunResults();
      leave(SolveState::Idle);
    } else {
      // a solve carried on keeps the time this run spent preparing
      {
        const std::lock_guard<std::mutex> lock(resultsMutex_);
        if (problem_.getSolveState() == ProblemState::Solving) {
          problem_.addTimeMs(runMs());
        }
        runTimeAdded_ = true;
      }
      leave(SolveState::Paused);
    }
    return false;
  }

  // Start the solve, or go to the position the problem holds. One that
  // cannot be restored ends the solve in Error, and the problem keeps what
  // it held (decision 0041): Continue fails the same way, Solve starts
  // from scratch.
  AssemblerError restored = AssemblerError::None;
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    restored = beginSolving(problem_, *a);
  }
  if (restored != AssemblerError::None) {
    {
      const std::lock_guard<std::mutex> lock(failureMutex_);
      failure_ = SolveFailure{restored, 0, std::string(errorMessage(restored)), {}, 0};
    }
    leave(SolveState::Error);
    return false;
  }

  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    assembler_ = std::move(a);
    published_ = assembler_.get();
  }
  withdraw.armed = false;
  return true;
}

void SolveSession::assembleAndTakeApart(const Plan& plan) {
  const SolveOptions& o = plan.options;
  if (state_.load() == SolveState::Preparing) {
    state_.advance(SolveState::Assembling);
  }
  // A search that cannot write its folder would lose what outgrows its
  // memory and could not save itself: the run pauses before it begins,
  // where it stands, and Continue tries again (once the folder is back, or
  // another is chosen).
  if (sliding_ && o.disassemble && !folderWritable(o.sliding.workDir)) {
    endRun(RunEnd::Stopped);
    return;
  }
  // the searches' memory is shared with the other solves' while this runs
  MemoryShare::Lease lease;
  if (sliding_ && o.disassemble && o.memoryShare) {
    lease = o.memoryShare->join();
  }

  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    // the position is the running assembler's now; the one a pause wrote
    // would be behind it
    problem_.clearAssemblerState();
    // solutions found with turns are saved where older versions skip them
    if (o.checkRotations) {
      problem_.setSolutionsWithRotations(true);
    }
    // a solve that carries on thins its kept solutions as far as one that
    // had found as many would have (start() of the solve thread)
    dropMultiplicator_ = 1;
    std::uint64_t n = 0;
    if (action_ == Action::SaveAssemblies || action_ == Action::CountAssemblies) {
      n = problem_.numAssembliesKnown() ? problem_.getNumAssemblies() : 0;
    } else {
      n = problem_.numSolutionsKnown() ? problem_.getNumSolutions() : 0;
    }
    const std::uint64_t drop = std::max(o.solutionDrop, 1U);
    while (o.solutionLimit != 0 && n + drop > 2 * std::uint64_t{o.solutionLimit} * drop) {
      dropMultiplicator_ *= 2;
      n = (n + 1) / 2;
    }
  }

  // The threads: with a count, the assembly search gets its share of it
  // while it runs beside the take-apart; without, every core, as the
  // original without a thread limit. A sliding run that searches its
  // starts has one: its assembly search stops at every start
  // (searchStarts), and the slide searches have the threads.
  const unsigned int budget = o.threads > 0 ? std::min(o.threads, kMaxThreads) : hardwareThreads();
  unsigned int requested = 0;
  if (o.threads > 0) {
    requested = o.disassemble ? splitThreads(budget).assembly : budget;
  }
  const bool searchesStarts = sliding_ && o.disassemble && !o.justCount;
  const unsigned int assemblyThreads = searchesStarts ? 1 : requested > 0 ? requested : budget;
  assemblerThreads_.store(assemblyThreads, std::memory_order_relaxed);
  ThreadPool assemblyPool(assemblyThreads);
  SearchOptions search = o.search;
  search.threads = assemblyThreads;
  search.pool = &assemblyPool;

  // The take-aparts of this run (none: a run that only assembles, or a
  // sliding one); the search's threads count as busy cores of theirs while
  // it runs beside them.
  TakeApartPool* takeAparts = nullptr;
  if (o.disassemble && !sliding_) {
    const TakeApartThreads workers = chooseWorkers(o, budget);
    takeAparts = startWorkers(plan, workers.workers, workers.beside, budget, assemblyThreads);
  }
  // a sliding run searches each start between two calls of the assembly
  // search (searchStarts); a full search spreads its levels over the solve's
  // threads (solveThreadBudget)
  if (o.disassemble && sliding_) {
    slide_.pool = std::make_unique<ThreadPool>(budget);
  }

  beginPhase(Phase::Assemble);

  // What a paused run had not finished with comes first.
  searchWaiting(o);

  RunEnd end = RunEnd::Stopped;
  // a carried-on start that ran out of disk again pauses the run before
  // any new start is found
  if (slide_.diskHalted) {
    // (the assembly search stays where it stands)
  } else if (searchesStarts) {
    end = searchStarts(o, search, plan.assemblyToken);
  } else {
    end = assembler_->assemble([this](Assembly a) { return onAssembly(std::move(a)); }, search,
                               plan.assemblyToken);
  }
  endPhase(assemblyMs_);
  if (takeAparts != nullptr) {
    // no search beside the take-aparts any more: every worker may work
    takeAparts->searchOver();
  }

  // What is left to take apart. After a stop that is soon over: the
  // take-aparts under way end, and they and those not begun come back to
  // wait for the next run (takenApart). What a worker threw comes out here.
  const bool drain = !runStopRequested();
  if (drain) {
    beginPhase(Phase::Drain);
    if (o.disassemble && pending_.load(std::memory_order_acquire) > 0) {
      state_.advance(SolveState::Draining);
    }
  }
  if (takeAparts != nullptr) {
    takeAparts->finish();
    pending_.store(0, std::memory_order_relaxed);
  }
  if (drain) {
    endPhase(drainMs_);
  }
  slide_.pool.reset();

  noteSlideRun(o);

  endRun(end);
}

// A sliding run that searches (Find Solutions) searches each start with the
// assembly search stopped, where the solve thread searched it inside the
// assembler's callback: the callback keeps the start aside and stops that
// call of the search (onSlideStart), the start is searched here
// (searchWaiting), and the next call carries on past it. So the assembler's
// position is in hand all through a start's search, the first of a fresh
// Solve's included, and a file saved meanwhile holds the solve as it stands
// (saveCopy). A stop asked for meanwhile (a pause, an abort, a save point)
// makes the next call come back at once with nothing found; one that
// answers Finished is not called again.
RunEnd SolveSession::searchStarts(const SolveOptions& o, const SearchOptions& search,
                                  const StopToken& token) {
  // The assembly search is the plain one, on one thread: it stops at every
  // start, and a stopped plain search is its stack of rows, which costs
  // next to nothing to save and to carry on from. A split or vector search
  // stopped is left as the branches it had not tried, more of them with
  // every stop: a position that grows with the starts found, written and
  // gone through again at each one. (Its threads were of little use
  // besides: the starts are handed over one at a time, each searched before
  // the next is taken.) A search an earlier run left stopped as a split or
  // vector one carries on that way all the same (Assembler::assemble). It
  // also hands the starts over in one order whatever the thread count.
  SearchOptions plain = search;
  plain.threads = 1;
  plain.vectorSearch = false;
  // The plain search stops right after the start it hands over, before it
  // knows that it is through, where the vector search of a board with one
  // start had come to its end at the hand-over: a pause left the position
  // of a search that is through, and a solve whose start was searched to
  // the end with a save point asked for meanwhile (the search had no folder
  // to save itself in, or ended by itself at the level's end a pause was
  // wished for) finished, instead of pausing with nothing to carry on. So
  // the search of a matrix that holds one assembly at the most goes on to
  // its end right after the hand-over, before the start is searched,
  // whatever save point is asked for (the run's token: a pause or an abort
  // alone stops it): it has a few steps to go and nothing to find. The
  // search for a start, and any other search between two starts, is stopped
  // by a save point as ever.
  const AssemblyCallback aside = [this](Assembly a) { return onSlideStart(std::move(a)); };
  for (;;) {
    RunEnd end = assembler_->assemble(aside, plain, token);
    bool found = false;
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      found = !slide_.found.empty();
    }
    // through, or stopped before its next start
    if (!found) {
      return end;
    }
    if (oneAssemblyAtMost_ && end != RunEnd::Finished) {
      end = assembler_->assemble(aside, plain, runToken());
    }
    if (foundHook_) {
      foundHook_();
    }
    searchWaiting(o);
    // (out of disk: no start after this one, as for one that had waited)
    if (slide_.diskHalted || end == RunEnd::Finished) {
      return end;
    }
  }
}

// On a thread of the assembly search, never two at once. The start is in no
// list of the problem's until searchWaiting takes it with the position
// after it: a save copy taken in between is the solve at the position
// before it, from which the search finds it again.
bool SolveSession::onSlideStart(Assembly assembly) {
  // A piece with starts for only some of its copies may also sit on
  // neutral cells: a layout that leaves one of its starts empty is no
  // start, and the search goes on.
  if (!sliding::startFillsStamps(puzzle_, problem_, assembly)) {
    return true;
  }
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  slide_.found.push_back(std::move(assembly));
  return false;
}

// Assemblies the run had counted go straight to be taken apart, the others
// as if just found. The list is the session's while the run goes through
// it (waiting_), so that a save copy taken meanwhile has every start: those
// the run has not come to, the one under search (SlideRun::current, which
// leaves the list and is set in one hold) and those gone back to the
// problem's.
void SolveSession::searchWaiting(const SolveOptions& o) {
  // A sliding run that searches does so with the assembly search stopped:
  // the assembler stands where the run found it, or right after the start
  // it just handed over. Its position, which the problem holds no longer
  // (the run took it over), is kept for a save, and becomes the save copy's
  // in the hold of the lock that takes the starts found since the last one
  // (SlideRun::idleAt).
  const bool searches = sliding_ && o.disassemble && !o.justCount;
  bool any = false;
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    any = !problem_.getPending().empty() || !slide_.found.empty();
  }
  SavedPosition at;
  if (searches && any) {
    at = assembler_->savePosition();
  }
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    waiting_ = problem_.takePending();
    for (Assembly& start : slide_.found) {
      waiting_.push_back(PendingAssembly{std::move(start), false, 0, 0});
    }
    slide_.found.clear();
    waitingAt_ = 0;
    if (searches && any) {
      slide_.idleAt = std::move(at);
      slide_.current.reset();
      slide_.moved.reset();
      slide_.idle = true;
    }
  }
  for (;;) {
    std::optional<PendingAssembly> p;
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      if (waitingAt_ >= waiting_.size()) {
        break;
      }
      p = std::move(waiting_[waitingAt_++]);
      // (a start whose search stopped at a save point is the run's last: the
      // first one is searched even when the save point was asked for before
      // it began, so that the run gets somewhere)
      if (runStopRequested() || slide_.diskHalted || slide_.savePointCut) {
        problem_.addPending(std::move(*p));
        continue;
      }
      if (p->counted && (!o.disassemble || sliding_)) {
        // counted for a take-apart this run does not do: kept for one that does
        problem_.addPending(std::move(*p));
        continue;
      }
      if (!p->counted && slide_.idle) {
        slide_.current = p->assembly;
      }
    }
    if (!p->counted) {
      (void)onAssembly(std::move(p->assembly), true);
    } else {
      enqueue(TakeApartTask{std::move(p->assembly), p->assemblyNumber, p->solutionNumber, 0});
    }
  }
  const std::lock_guard<std::mutex> lock(resultsMutex_);
  waiting_.clear();
  waitingAt_ = 0;
}

void SolveSession::endRun(RunEnd end) {
  const std::uint64_t ms = runMs();
  StopKind stop = runStopKind();

  // A sliding search carried on in Efficiency mode from a saved search
  // that keeps every level (SlideRun::keptFull): the abort canceled the
  // search with a window (the level search threw it away), and the solve
  // ends as after a pause, its start pending and that saved search kept
  // (abort() tidies up).
  if (stop == StopKind::Abort) {
    bool keep = false;
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      keep = abortKeepsFull();
    }
    if (keep) {
      slide_.abortKept.store(true, std::memory_order_release);
      stop = StopKind::Pause;
    }
  }

  if (stop == StopKind::Abort) {
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      dropRunResults();
    }
    dropAssembler();
    leave(SolveState::Idle);
    return;
  }

  // A pause, a save point, or the search is through and everything taken
  // apart. Assemblies still waiting (counted for a take-apart this run did
  // not do) keep the solve open: Paused with the search through, and the
  // next run that takes apart finishes it.
  bool finished = false;
  bool savePoint = false;
  bool unsaved = false;
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    finished = stop == StopKind::None && end == RunEnd::Finished && problem_.getPending().empty();
    // Paused at the save point asked for and for nothing else (not a
    // pause, not a slide search out of disk). The assembly search may be
    // through all the same, with the start a slide search stopped at still
    // to search.
    savePoint = !finished && stop == StopKind::None && savePointRequested() && !slide_.diskHalted;
    unsaved = slide_.stopUnsaved;
  }
  // Whoever asked for the save point saves and carries the solve on
  // (progress().atSavePoint). Not where a pause was wished for the end of a
  // level (pauseAtLevelEnd), taken as a level ended or still kept as the
  // run stops here (asked for while its search already stopped at a level's
  // end for the save point; or waiting for the next start's search, which
  // the save point did not let begin): the run stopped with nothing cut, as
  // wished, and the pause is the user's. The run says that instead
  // (progress().pausedAtLevelEnd), and nobody carries it on, whoever asked
  // for a save point as well. A search that could not save itself as it
  // stopped is searched again, from its first move or from an earlier
  // save: the run is the user's pause all the same, and says neither. (Not
  // under the results lock: the wish is settled under the run lock, and
  // this keeps the two apart.)
  const bool wished = savePoint && takeLevelEndAtSavePoint();
  atSavePoint_.store(savePoint && !wished, std::memory_order_relaxed);
  pausedAtLevelEnd_.store(wished && !unsaved, std::memory_order_relaxed);
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    problem_.addTimeMs(ms);
    runTimeAdded_ = true;
    // what the GUI recorded when a solve stopped (recordSearchStats): the
    // sliding searches' count, which went on from the problem's, and the
    // assembler's, which carries its own on
    if (sliding_) {
      problem_.setSearchStats(
          slideProgress_.load(std::memory_order_relaxed),
          std::max(problem_.getSearchDepth(), searchDepth_.load(std::memory_order_relaxed)),
          problem_.getTriedApart());
    } else {
      problem_.setSearchStats(std::max(problem_.getSearched(), assembler_->iterations()),
                              problem_.getSearchDepth(),
                              problem_.getTriedApart() + completed_.load(std::memory_order_relaxed));
    }
    if (finished) {
      problem_.finishedSolving();
      // the forecast is for a solve under way
      problem_.setSlideLevelMs({});
      problem_.setSlideCut({});
    } else {
      storePosition(problem_, *assembler_);
    }
  }
  // A search removes its folder as it ends, but a saved search of the
  // problem that this run could not carry on (saved by a build or with
  // options that name it differently) would stay, listed as a paused solve
  // of a problem that is solved.
  if (finished && sliding_) {
    sliding::discardSaved(puzzle_, problem_, options_.sliding.workDir);
  }
  leave(finished ? SolveState::Finished : SolveState::Paused);
}

void SolveSession::failRun(const std::exception_ptr& error) {
  // Everything stops; what the solve found is thrown away, as the original
  // did after an assert in its solve thread.
  requestStop(runStop_, StopKind::Abort);
  stopWorkers();

  // an exception out of a phase skipped its end: no time runs on
  phase_.store(Phase::None, std::memory_order_release);

  SolveFailure f;
  try {
    std::rethrow_exception(error);
  } catch (const InternalError& e) {
    f.message = e.what();
    f.file = e.file();
    f.line = e.line();
  } catch (const std::bad_alloc&) {
    f.message = "The solver ran out of memory.";
  } catch (const std::exception& e) {
    f.message = e.what();
  } catch (...) {
    f.message = "unknown error";
  }

  if (assembler_) {
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      dropRunResults();
    }
    dropAssembler();
  }
  {
    const std::lock_guard<std::mutex> lock(failureMutex_);
    failure_ = std::move(f);
  }
  if (isActive(state_.load())) {
    leave(SolveState::Error);
  }
}

StopToken SolveSession::runToken() const { return runStop_.token(); }

StopToken SolveSession::dropToken() const { return runDrop_.token(); }

bool SolveSession::runStopRequested() const { return runStop_.stopRequested(); }

StopKind SolveSession::runStopKind() const { return runStop_.kind(); }

StopToken SolveSession::assemblyToken() const { return assemblyStop_.token(); }

// A save point was asked for and nothing stronger: no pause, no abort.
bool SolveSession::savePointRequested() const {
  return assemblyStop_.stopRequested() && !runStop_.stopRequested();
}

// ---- what is found -----------------------------------------------------------------

bool SolveSession::onAssembly(Assembly assembly, bool waited) {
  // A piece with starts for only some of its copies may also sit on
  // neutral cells: a layout that leaves one of its starts empty is no start.
  if (sliding_ && !sliding::startFillsStamps(puzzle_, problem_, assembly)) {
    if (waited) {
      // (passed over: a save copy has it no longer)
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      slide_.current.reset();
    }
    return true;
  }
  // Found after a pause was asked for: the search will not report it
  // again, so it is kept for the next run.
  if (runStopRequested()) {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    slide_.current.reset();
    problem_.addPending(PendingAssembly{std::move(assembly), false, 0, 0});
    return true;
  }

  if (sliding_) {
    return onSlidingAssembly(std::move(assembly));
  }

  switch (action_) {
    case Action::CountAssemblies:
      break;

    case Action::SaveAssemblies: {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      const std::uint64_t drop = std::uint64_t{std::max(runOptions_.solutionDrop, 1U)} *
                                 dropMultiplicator_;
      if (problem_.getNumAssemblies() % drop == 0) {
        problem_.addSolution(std::move(assembly));
      }
      break;
    }

    case Action::CountSolutions:
    case Action::SaveSolutions:
      if (assembly.placementCount() <= 1) {
        // one piece: nothing to take apart
        const std::lock_guard<std::mutex> lock(resultsMutex_);
        if (action_ == Action::SaveSolutions) {
          problem_.addSolution(std::move(assembly));
        }
        problem_.incNumSolutions();
      } else {
        TakeApartTask task{std::move(assembly), 0, 0, 0};
        {
          const std::lock_guard<std::mutex> lock(resultsMutex_);
          task.assemblyNumber = problem_.getNumAssemblies();
          task.solutionNumber = problem_.getNumSolutions();
        }
        enqueue(std::move(task));
      }
      break;
  }

  const std::lock_guard<std::mutex> lock(resultsMutex_);
  problem_.incNumAssemblies();
  trimSavedSolutions();
  applyLiveSort();
  return true;
}

void SolveSession::enqueue(TakeApartTask task) {
  const unsigned int p = pending_.fetch_add(1, std::memory_order_acq_rel) + 1;
  unsigned int peak = peakPending_.load(std::memory_order_relaxed);
  while (p > peak &&
         !peakPending_.compare_exchange_weak(peak, p, std::memory_order_relaxed)) {
  }

  if (task.assembly.placementCount() <= 1) {
    // one piece (of a file's waiting assemblies: onAssembly() keeps its
    // own): nothing to take apart
    {
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      if (action_ == Action::SaveSolutions) {
        problem_.addSolution(std::move(task.assembly), task.assemblyNumber);
      }
      problem_.incNumSolutions();
    }
    completed_.fetch_add(1, std::memory_order_relaxed);
    pending_.fetch_sub(1, std::memory_order_acq_rel);
    return;
  }

  // When assemblies come faster than they are taken apart, the thread that
  // found this one waits in submit() until there is room: the queue (and
  // the memory it takes) stays small and the cores go to the take-aparts.
  // A stop ends the wait: what is queued comes back as stopped.
  SL_ASSERT(takeAparts_ != nullptr);
  takeAparts_->submit(std::move(task.assembly), task.assemblyNumber, task.solutionNumber);
}

// What a take-apart found, from the pool's workers, several at once, in no
// order (the lists are sorted by what is in them, and by the numbers the
// assembly was found with).
void SolveSession::takenApart(TakeApartTask& task, TakeApartResult& r) {
  // one assembly less to take apart, however this ends
  struct OneLess {
    std::atomic<unsigned int>& pending;
    ~OneLess() { pending.fetch_sub(1, std::memory_order_acq_rel); }
  };
  const OneLess oneLess{pending_};
  const auto done = [this, &task] {
    disasmMsTotal_.fetch_add(task.takeApartNs / 1'000'000, std::memory_order_relaxed);
    completed_.fetch_add(1, std::memory_order_relaxed);
  };

  if (r.tooDeep) {
    // Neither a solution nor an assembly that cannot be taken apart: the
    // run ends in an error that says why (cleanup item 18.5), as any
    // failure of a worker's does.
    throw std::runtime_error(Disassembler::tooDeepMessage());
  }
  if (!r.separation) {
    if (r.stopped) {
      // stopped part way (or before it began) is not "cannot come apart":
      // counted already, taken apart on the next run
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      problem_.addPending(PendingAssembly{std::move(task.assembly), true, task.assemblyNumber,
                                          task.solutionNumber});
      return;
    }
    inseparable_.fetch_add(1, std::memory_order_relaxed);
    if (runOptions_.keepAssemblies) {
      // kept at the end, below every solution; past the limit the newest goes
      const std::lock_guard<std::mutex> lock(resultsMutex_);
      if (action_ == Action::SaveSolutions) {
        problem_.addSolution(std::move(task.assembly), task.assemblyNumber);
        const unsigned int limit = runOptions_.solutionLimit;
        if (limit != 0 && problem_.getNumberOfSavedSolutions() > limit) {
          dropSolution(problem_.getNumberOfSavedSolutions() - 1);
        }
      }
    }
    done();
    return;
  }

  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    if (action_ == Action::SaveSolutions) {
      addSolution(task, std::move(*r.separation));
      applyLiveSort();
    }
    problem_.incNumSolutions();
  }
  done();
}

// Under resultsMutex_.
void SolveSession::addSolution(TakeApartTask& task, Separation separation) {
  const SolveOptions& o = runOptions_;
  const std::uint64_t asmNum = task.assemblyNumber;

  // Where it goes in a sorted list: after every solution with a better or
  // equal key, and among equal keys by assembly number (the original
  // placed equals in the order its workers finished). Kept assemblies
  // (keepAssemblies) have no disassembly and stay after every solution.
  const bool aboveAssemblies = o.keepAssemblies;
  const auto sortedIndex = [this, asmNum, aboveAssemblies](unsigned int key, auto keyOf) {
    unsigned int lo = 0;
    unsigned int hi = problem_.getNumberOfSavedSolutions();
    while (lo < hi) {
      const unsigned int mid = lo + (hi - lo) / 2;
      const Solution& sol = problem_.getSavedSolution(mid);
      const Disassembly* s2 = sol.getDisassemblyInfo();
      const bool before =
          s2 == nullptr ? aboveAssemblies
                        : (keyOf(*s2) < key || (keyOf(*s2) == key && sol.getAssemblyNumber() > asmNum));
      if (before) {
        hi = mid;
      } else {
        lo = mid + 1;
      }
    }
    return lo;
  };

  unsigned int pos = 0xFFFFFFFF;
  switch (o.order) {
    case SolutionOrder::Moves:
      pos = sortedIndex(separation.sumMoves(), [](const Disassembly& d) { return d.sumMoves(); });
      break;
    case SolutionOrder::Rotations:
      pos = sortedIndex(separation.sumRotations(),
                        [](const Disassembly& d) { return d.sumRotations(); });
      break;
    case SolutionOrder::Level:
      for (unsigned int i = 0; i < problem_.getNumberOfSavedSolutions(); i++) {
        const Solution& sol = problem_.getSavedSolution(i);
        const Disassembly* s2 = sol.getDisassemblyInfo();
        if (s2 == nullptr) {
          if (aboveAssemblies) {
            pos = i;
            break;
          }
          continue;
        }
        const int c = s2->compare(separation);
        if (c < 0 || (c == 0 && sol.getAssemblyNumber() > asmNum)) {
          pos = i;
          break;
        }
      }
      break;
    case SolutionOrder::Unsorted: {
      // every drop-th; trimSavedSolutions thins the rest
      const std::uint64_t drop = std::uint64_t{std::max(o.solutionDrop, 1U)} * dropMultiplicator_;
      if (task.solutionNumber % drop != 0) {
        return;
      }
      if (o.keepAssemblies) {
        // above the kept assemblies, which have no disassembly
        unsigned int lo = 0;
        unsigned int hi = problem_.getNumberOfSavedSolutions();
        while (lo < hi) {
          const unsigned int mid = lo + (hi - lo) / 2;
          if (problem_.getSavedSolution(mid).getDisassemblyInfo() == nullptr) {
            hi = mid;
          } else {
            lo = mid + 1;
          }
        }
        pos = lo;
      }
      break;
    }
  }

  if (o.dropDisassemblies) {
    SeparationInfo info(separation);
    problem_.addSolution(std::move(task.assembly), std::move(info), asmNum, task.solutionNumber,
                         pos);
  } else {
    problem_.addSolution(std::move(task.assembly), std::move(separation), asmNum,
                         task.solutionNumber, pos);
  }

  // the sorted lists keep the best solutionLimit
  if (o.order != SolutionOrder::Unsorted && o.solutionLimit != 0 &&
      problem_.getNumberOfSavedSolutions() > o.solutionLimit) {
    dropSolution(problem_.getNumberOfSavedSolutions() - 1);
  }
}

// Under resultsMutex_. Past the limit, one of the kept solutions goes, so
// that those kept stay spread evenly over all found; when a whole round
// has gone, every other one is kept from then on. A sliding run counts by
// the solutions whatever it saves (the solve thread's SOL_DISASM), and the
// index is the solve thread's unsigned int (no solution yet makes it
// 0xFFFFFFFF there).
void SolveSession::trimSavedSolutions(bool bySolutions) {
  const unsigned int limit = runOptions_.solutionLimit;
  if (limit == 0 || problem_.getNumberOfSavedSolutions() <= limit) {
    return;
  }
  const std::uint64_t drop = std::uint64_t{std::max(runOptions_.solutionDrop, 1U)} *
                             dropMultiplicator_;
  std::uint64_t idx = static_cast<unsigned int>(
      action_ == Action::SaveAssemblies && !bySolutions ? problem_.getNumAssemblies() - 1
                                                         : problem_.getNumSolutions() - 1);
  idx = (idx % (limit * drop)) / drop;
  if (idx == limit - 1) {
    dropMultiplicator_ *= 2;
  }
  dropSolution(static_cast<unsigned int>(idx + 1));
}

// Under resultsMutex_.
void SolveSession::applyLiveSort() {
  const int method = liveSort_.load(std::memory_order_relaxed);
  if (method >= 0 && problem_.getNumberOfSavedSolutions() >= 2) {
    problem_.keepSolutionsSorted(method);
  }
}

// ---- the take-apart workers --------------------------------------------------------

TakeApartPool* SolveSession::startWorkers(const Plan& plan, unsigned int workers,
                                          unsigned int beside, unsigned int budget,
                                          unsigned int searchCores) {
  const SolveOptions& o = plan.options;
  workerCount_.store(workers, std::memory_order_relaxed);

  // A take-apart with no others waiting spreads each level of its search
  // over the cores nothing else is using. The shapes are final here (the
  // hotspots were reset before the matrix): the disassemblers warm their
  // caches.
  auto threads = std::make_unique<ThreadPool>(budget);
  TakeApartPoolOptions po;
  po.workers = workers;
  po.besideSearch = std::min(beside, workers);
  po.searchCores = searchCores;
  po.takeApart = o.takeApart;
  po.takeApart.rotations = o.checkRotations;
  po.takeApart.solver = o.solver;
  po.takeApart.pool = threads.get();
  po.takeApart.sample = &sample_;
  // each result as it is there: no solution waits for a long take-apart
  // found before it
  po.ordered = false;
  // a worker that throws ends the run (assembleAndTakeApart gets what it
  // threw from finish())
  po.onFailure = [this] { requestStop(runStop_, StopKind::Abort); };
  auto pool = std::make_unique<TakeApartPool>(
      puzzle_, problem_, po,
      [this](TakeApartTask& task, TakeApartResult& r) { takenApart(task, r); }, runToken());
  TakeApartPool* running = pool.get();
  {
    // the last run's take-aparts go before the threads they used, their
    // times kept with the solve's where it is the same solve
    const std::lock_guard<std::mutex> lock(runMutex_);
    if (takeAparts_ && takeApartsOfSolve_) {
      const TakeApartTimes last = takeAparts_->times();
      earlierTakeAparts_ += last.finished;
      earlierTakeApartNs_ += last.finishedNs;
    }
    takeAparts_.swap(pool);
    takeApartThreads_.swap(threads);
    takeApartsOfRun_ = true;
    takeApartsOfSolve_ = true;
  }
  pool.reset();
  threads.reset();
  return running;
}

// The end of a run that failed: the take-aparts stop, and what they had
// not handed on is dropped with everything else the solve found. Nothing
// to do after a run that ended as it should (finish()).
void SolveSession::stopWorkers() {
  if (takeAparts_) {
    takeAparts_->close();
  }
  pending_.store(0, std::memory_order_relaxed);
}

// ---- progress and statistics -------------------------------------------------------

void SolveSession::beginPhase(Phase phase) {
  phaseOriginNs_.store(nowNs(), std::memory_order_relaxed);
  phase_.store(phase, std::memory_order_release);
}

void SolveSession::endPhase(std::atomic<std::uint64_t>& total) {
  total.store(msSince(phaseOriginNs_.load(std::memory_order_relaxed)), std::memory_order_relaxed);
  phase_.store(Phase::None, std::memory_order_release);
}

std::uint64_t SolveSession::runMs() const {
  const std::int64_t origin = runOriginNs_.load(std::memory_order_relaxed);
  return origin != 0 ? msSince(origin) : 0;
}

std::uint64_t SolveSession::phaseMs() const {
  return msSince(phaseOriginNs_.load(std::memory_order_relaxed));
}

float SolveSession::averageDisassemblySeconds() const {
  const unsigned int n = completed_.load(std::memory_order_relaxed);
  if (n == 0) {
    return 0;
  }
  return static_cast<float>(disasmMsTotal_.load(std::memory_order_relaxed)) / 1000.0F /
         static_cast<float>(n);
}

std::optional<SolveFailure> SolveSession::failure() const {
  const std::lock_guard<std::mutex> lock(failureMutex_);
  return failure_;
}

void SolveSession::addLog(LogLevel level, std::string text) {
  if (logHook_) {
    logHook_(level, text);
  }
  const std::lock_guard<std::mutex> lock(logMutex_);
  // a caller that never takes them keeps the newest few thousand
  constexpr std::size_t kMaxLogLines = 4096;
  if (log_.size() >= kMaxLogLines) {
    log_.erase(log_.begin());
  }
  log_.push_back(LogLine{level, std::move(text)});
}

std::vector<LogLine> SolveSession::takeLog() {
  const std::lock_guard<std::mutex> lock(logMutex_);
  std::vector<LogLine> lines;
  lines.swap(log_);
  return lines;
}

std::string SolveSession::note() const {
  const std::lock_guard<std::mutex> lock(failureMutex_);
  return note_;
}

std::optional<FolderFailure> SolveSession::folderFailure() const {
  const std::lock_guard<std::mutex> lock(failureMutex_);
  return folderFailure_;
}

std::optional<sliding::SlideDiskStop> SolveSession::slideDiskStop() const {
  // only while the solve waits for Continue (not once aborted or through)
  if (state_.load() != SolveState::Paused) {
    return std::nullopt;
  }
  const std::lock_guard<std::mutex> lock(failureMutex_);
  return slideDiskStop_;
}

std::optional<sliding::SlideFolderUse::Folders> SolveSession::foldersInUse() const {
  if (!isActive(state_.load()) || !searchesOurs_.load(std::memory_order_acquire)) {
    return std::nullopt;
  }
  return slide_.folders.folders();
}

SolveSession::SearchesLock SolveSession::lockSearches(FileLock& lock) const {
  std::string path;
  std::string folder;
  if (sliding_ && options_.disassemble) {
    folder = options_.sliding.workDir;
    path = sliding::solveLockPath(puzzle_, problem_, folder);
  } else if (stacking_ &&
             panex::runsOnPanexSearch(puzzle_, problem_,
                                      options_.stacking.solver == stacking::StackingSolver::Panex)) {
    folder = options_.stacking.workDir;
    path = panex::solveLockPath(puzzle_, problem_, folder);
  }
  if (path.empty()) {
    return SearchesLock::NoFolders;
  }
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  if (lock.tryAcquire(path) == FileLock::Outcome::Busy) {
    return SearchesLock::Busy;
  }
  // what solves that crashed left (the cache manager does not list them)
  (void)removeStaleLocks(folder);
  return SearchesLock::Ours;
}

void SolveSession::leave(SolveState state) {
  searchLock_.release();
  // a pause wished for the end of a level goes with the run (one that a
  // call slips in after this is cleared as the next run begins: resetRun)
  slide_.levelEnd.store(SlideRun::LevelEnd::None, std::memory_order_release);
  state_.advance(state);
}

bool SolveSession::folderWritable(const std::string& folder) {
  if (folder.empty()) {
    return true;
  }
  std::string reason = folderWriteError(folder);
  if (reason.empty()) {
    return true;
  }
  const std::lock_guard<std::mutex> lock(failureMutex_);
  folderFailure_ = FolderFailure{folder, std::move(reason)};
  return false;
}

SolveProgress SolveSession::progress() const {
  SolveProgress p;
  p.elapsedMs = runMs();

  const SolveState st = state_.load();
  p.state = st;
  bool stopping = false;
  bool rotations = false;
  bool slideRun = false;
  float af = lastFinished_.load(std::memory_order_relaxed);
  PrepareProgress prep;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    // (a pause at the end of the level, once the level has ended, is a stop
    // under way like any other: the search saves itself)
    const SlideRun::LevelEnd levelEnd = slide_.levelEnd.load(std::memory_order_acquire);
    stopping = isActive(st) &&
               (runStop_.stopRequested() || levelEnd == SlideRun::LevelEnd::Taken);
    p.pausing = stopping && runStop_.kind() != StopKind::Abort;
    // (told by slidingProgress with the stop's progress, or not at all)
    p.stopDropped = runDrop_.stopRequested();
    p.slidePauseAtEnd = isActive(st) && levelEnd != SlideRun::LevelEnd::None;
    p.slideCanWait = canWaitLocked();
    rotations = runOptions_.checkRotations;
    slideRun = runOptions_.disassemble;
    p.panexSearch = stacking_ && runOnPanex_;
    if (published_ != nullptr) {
      af = published_->finished();
      p.iterations = published_->iterations();
      prep = published_->prepareProgress();
    }
    // the take-aparts under way
    if (takeAparts_) {
      p.running = takeAparts_->progress();
    }
    p.disassembly = runOptions_.disassemble && takeAparts_ != nullptr;
    p.savePointMs = savePointEstimateLocked(st);
  }
  af = std::clamp(af, 0.0F, 1.0F);
  p.assemblyFraction = af;

  double usedSeconds = 0;
  unsigned int parts = 0;
  unsigned int pieces = 0;
  // a sliding run's starts still to search: under way, or left by a pause
  std::size_t slideOpen = 0;
  bool slideHeld = false;
  std::uint64_t deepest = 0;
  bool slideTiming = false;
  std::uint64_t slideEarlierMs = 0;
  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    p.assemblies = problem_.numAssembliesKnown() ? problem_.getNumAssemblies() : 0;
    p.solutions = problem_.numSolutionsKnown() ? problem_.getNumSolutions() : 0;
    if (problem_.usedTimeKnown()) {
      usedSeconds = static_cast<double>(problem_.getUsedMs()) / 1000.0;
      p.usedMs = problem_.getUsedMs();
    }
    // this run's time until its end adds it to the problem's
    if (isActive(st) && !runTimeAdded_) {
      p.usedMs += p.elapsedMs;
    }
    parts = problem_.getNumberOfParts();
    pieces = problem_.getNumberOfPieces();
    // (with those the run has in hand: found by the assembly search and not
    // taken in yet, waiting for the run to come to them, and the one under
    // search, from the hold that takes it to the one that counts it)
    slideOpen = problem_.getPending().size() + slide_.found.size() +
                (waiting_.size() - std::min(waitingAt_, waiting_.size()));
    slideHeld = slide_.current.has_value();
    // the deepest the solve's slide searches went, as the problem keeps it
    deepest = sliding_ && !stacking_ ? problem_.getSearchDepth() : 0;
    p.slideLevelMs = problem_.getSlideLevelMs();
    slideTiming = slide_.levelTiming;
    if (slideTiming) {
      // (with what earlier runs spent on the move before a pause cut it, as
      // the move's time will count it once it ends; of that, the time held
      // in the work their pauses kept, which this run may go on from)
      p.slideLevelRunningMs = slideCutAt(std::chrono::steady_clock::now()).ms;
      if (const SlideCutTime cut = problem_.getSlideCut();
          cut.move == p.slideLevelMs.size() + 1) {
        slideEarlierMs = cut.keptMs;
      }
    }
  }
  slideOpen += slideHeld ? 1 : slide_.searching.load(std::memory_order_relaxed);
  p.searched = slideProgress_.load(std::memory_order_relaxed);
  p.searchDepth = std::max(deepest, searchDepth_.load(std::memory_order_relaxed));
  slidingProgress(p, st, stopping, slideTiming, slideEarlierMs);
  p.searchTraced = searchTraced_.load(std::memory_order_relaxed);
  p.disasmCompleted = completed_.load(std::memory_order_relaxed);
  p.disasmPending = pending_.load(std::memory_order_relaxed);
  p.disasmWorkers = workerCount_.load(std::memory_order_relaxed);
  p.assemblerThreads = assemblerThreads_.load(std::memory_order_relaxed);

  const Phase phase = phase_.load(std::memory_order_acquire);
  switch (st) {
    case SolveState::Idle:
      p.stage = SolveStage::Idle;
      break;
    case SolveState::Preparing:
      if (phase == Phase::Reduce) {
        p.stage = SolveStage::Reduce;
        p.pieces = pieces;
      } else {
        p.stage = SolveStage::Prepare;
        p.pieces = parts;
      }
      p.piece = std::min(prep.piece + 1, p.pieces);
      p.prepare = prep;
      break;
    case SolveState::Assembling:
      // the slide search and the stacking search report in their own way
      // (searched, searchDepth, searchTraced)
      p.stage = (sliding_ && slideRun) || stacking_ ? SolveStage::Other : SolveStage::Assemble;
      break;
    case SolveState::Draining:
      p.stage = SolveStage::Disassemble;
      break;
    case SolveState::Paused:
      p.stage = SolveStage::Paused;
      p.atSavePoint = atSavePoint_.load(std::memory_order_relaxed);
      p.pausedAtLevelEnd = pausedAtLevelEnd_.load(std::memory_order_relaxed);
      break;
    case SolveState::Finished:
      p.stage = SolveStage::Done;
      break;
    case SolveState::Error:
      p.stage = SolveStage::Error;
      break;
  }
  if (stopping) {
    p.stage = SolveStage::Stopping;
  }

  // the take-aparts under way, the longest running first
  std::sort(p.running.begin(), p.running.end(),
            [](const DisassemblyProgress& a, const DisassemblyProgress& b) {
              return a.elapsedMs > b.elapsedMs;
            });
  if (!p.running.empty() && p.running[0].levelSize > 0) {
    p.levelFraction = static_cast<float>(p.running[0].levelDone) /
                      static_cast<float>(p.running[0].levelSize);
  }

  // how long the assembly search has run, for what it has left; the
  // fraction covers what earlier runs of a continued solve did, too
  double asmSeconds = static_cast<double>(assemblyMs_.load(std::memory_order_relaxed)) / 1000.0;
  if (phase == Phase::Assemble) {
    asmSeconds += static_cast<double>(phaseMs()) / 1000.0;
  }
  asmSeconds += usedSeconds;

  const bool searching = p.stage == SolveStage::Assemble || p.stage == SolveStage::Disassemble;

  double asmLeft = -1;
  if (af >= 0.999F) {
    asmLeft = 0;
  } else if (af > 0.001F) {
    asmLeft = asmSeconds * (1.0 - static_cast<double>(af)) / static_cast<double>(af);
  }

  if (p.stage == SolveStage::Done) {
    p.overall = 1;
    p.secondsLeft = 0;

  } else if (!p.disassembly) {
    p.overall = af;
    if (searching) {
      p.secondsLeft = asmLeft;
    }
    // A sliding run searches each start as the assembly search finds it,
    // and that search is nearly through once it has found the last start:
    // a start still searched, or left for Continue by a pause, is not done.
    if (sliding_ && slideRun && slideOpen > 0) {
      const double done = static_cast<double>(p.assemblies);
      p.overall = static_cast<float>(static_cast<double>(af) * done /
                                     (done + static_cast<double>(slideOpen)));
    }

  } else {
    // assemblies the search has still to find, at the rate so far
    double future = 0;
    if (af > 0.0001F && af < 0.999F && p.assemblies > 0) {
      future = static_cast<double>(p.assemblies) * (1.0 - static_cast<double>(af)) /
               static_cast<double>(af);
    }

    // A take-apart under way counts by the separations it has found of the
    // ones it needs: the one thing known about how far it is.
    double partDone = 0;
    double runningSeconds = 0;
    for (const DisassemblyProgress& d : p.running) {
      if (d.pieces > 1) {
        partDone += static_cast<double>(d.separations) / static_cast<double>(d.pieces - 1);
      }
      runningSeconds += static_cast<double>(d.elapsedMs) / 1000.0;
    }
    partDone = std::min(partDone, static_cast<double>(p.disasmPending));

    const double done = static_cast<double>(p.disasmCompleted) + partDone;
    const double left = static_cast<double>(p.disasmPending) - partDone + future;
    const double total = done + left;

    double disasmFrac = 0;
    if (total < 1.0) {
      // none seen: with the search through, there is nothing to take apart
      disasmFrac = af >= 0.999F ? 1.0 : 0.0;
    } else {
      disasmFrac = done / total;
    }

    // how long a take-apart takes is only known once one is through
    const double avg = static_cast<double>(averageDisassemblySeconds());

    // The two sides count by what they cost: the whole assembly search at
    // the rate so far (thread-seconds) against all the take-aparts at the
    // average of the ones done. The bar then moves with the time spent of
    // the time the solve will take, whichever side is the slow one (the
    // idea is upstream's progressModel_c, Tom Burns). Before either can be
    // measured: half and half, or with turns, where taking apart is much
    // the slower side, one to four.
    double asmWeight = rotations ? 0.2 : 0.5;
    if (af > 0.02F && asmSeconds > 0 && avg > 0 && p.disasmCompleted > 0 && total >= 1.0) {
      const double threads =
          p.assemblerThreads > 0 ? static_cast<double>(p.assemblerThreads) : 1.0;
      const double asmCost = asmSeconds * threads / static_cast<double>(af);
      const double disCost = avg * total;
      asmWeight = asmCost / (asmCost + disCost);
    }
    p.overall = static_cast<float>(asmWeight * static_cast<double>(af) +
                                   (1.0 - asmWeight) * disasmFrac);
    double disLeft = -1;
    if (p.disasmPending == 0 && future < 0.5) {
      disLeft = 0;
    } else if (p.disasmCompleted > 0) {
      const double count = static_cast<double>(p.disasmPending) + future;
      const double busy = avg * static_cast<double>(p.running.size());
      double work = avg * count - std::min(runningSeconds, busy);
      work = std::max(work, 0.0);
      const double workers =
          std::clamp(static_cast<double>(p.disasmWorkers), 1.0, std::max(count, 1.0));
      disLeft = work / workers;
    }

    p.overallKnown = disLeft >= 0;

    if (searching && asmLeft >= 0 && disLeft >= 0) {
      p.secondsLeft = std::max(asmLeft, disLeft);
    }
  }

  if (p.stage != SolveStage::Done) {
    p.overall = std::clamp(p.overall, 0.0F, 0.999F);
    // an estimate that is corrected downwards does not take the bar back,
    // whichever thread asks
    p.overall = std::max(p.overall, progressShown_.load(std::memory_order_relaxed));
  }
  float shown = progressShown_.load(std::memory_order_relaxed);
  while (p.overall > shown &&
         !progressShown_.compare_exchange_weak(shown, p.overall, std::memory_order_relaxed)) {
  }
  // an aborted solve has thrown away what it did
  if (p.stage == SolveStage::Idle) {
    p.overall = 0;
  }

  return p;
}

SolveStats SolveSession::stats() const {
  SolveStats s;
  s.state = state_.load();
  s.hardwareThreads = hardwareThreads();
  s.assemblerThreads = std::max(assemblerThreads_.load(std::memory_order_relaxed), 1U);
  s.disasmWorkers = workerCount_.load(std::memory_order_relaxed);
  s.inseparable = inseparable_.load(std::memory_order_relaxed);
  s.pending = pending_.load(std::memory_order_relaxed);
  s.peakPending = peakPending_.load(std::memory_order_relaxed);
  s.disasmCompleted = completed_.load(std::memory_order_relaxed);
  s.disasmWorkMs = disasmMsTotal_.load(std::memory_order_relaxed);
  s.avgDisasmSeconds = averageDisassemblySeconds();
  s.assemblyProgress = lastFinished_.load(std::memory_order_relaxed);

  std::uint64_t rotationUs = 0;
  std::uint64_t linearUs = 0;
  {
    const std::lock_guard<std::mutex> lock(runMutex_);
    s.solver = runOptions_.solver;
    s.disassemblyEnabled = runOptions_.disassemble;
    s.rotationsEnabled = runOptions_.checkRotations;
    if (published_ != nullptr) {
      s.iterations = published_->iterations();
      s.assemblyProgress = published_->finished();
    }
    if (takeAparts_) {
      rotationUs = takeAparts_->rotationSearchUs();
      linearUs = takeAparts_->linearSearchUs();
      s.running = takeAparts_->progress();
    }
  }
  s.rotationSearchMs = rotationUs / 1000;
  s.linearSearchMs = linearUs / 1000;

  {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    s.assembliesFound = problem_.numAssembliesKnown() ? problem_.getNumAssemblies() : 0;
    s.solutionsFound = problem_.numSolutionsKnown() ? problem_.getNumSolutions() : 0;
  }

  s.prepareMs = prepareMs_.load(std::memory_order_relaxed);
  s.reduceMs = reduceMs_.load(std::memory_order_relaxed);
  s.assemblyMs = assemblyMs_.load(std::memory_order_relaxed);
  s.drainMs = drainMs_.load(std::memory_order_relaxed);
  switch (phase_.load(std::memory_order_acquire)) {
    case Phase::Prepare:
      s.prepareMs += phaseMs();
      break;
    case Phase::Reduce:
      s.reduceMs += phaseMs();
      break;
    case Phase::Assemble:
      s.assemblyMs += phaseMs();
      break;
    case Phase::Drain:
      s.drainMs += phaseMs();
      break;
    case Phase::None:
      break;
  }
  s.elapsedMs = runMs();
  return s;
}

}  // namespace sl
