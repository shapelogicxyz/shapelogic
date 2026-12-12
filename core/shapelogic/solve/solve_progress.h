// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Where a solve stands, from start to end: one picture for a front end, the
/// command line tools and anything else that shows progress, and the counts
/// and times of a debug statistics panel. Both are made by SolveSession
/// (progress(), stats()) and are plain values.
///
/// Ported from src/lib/solveprogress.h (solveProgress_c, activity()) and
/// solveStats_c of src/lib/solvethread.h.

#include "shapelogic/base/solve_state.h"
#include "shapelogic/solve/disassembler.h"
#include "shapelogic/solve/prepare_progress.h"
#include "shapelogic/solve/slide_forecast.h"
#include "shapelogic/solve/slide_phase.h"
#include "shapelogic/solve/solver_type.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sl {

/// What a solve is doing, finer than SolveState (solveProgress_c::Stage).
enum class SolveStage : std::uint8_t {
  Idle,         ///< nothing has run yet, or the results were thrown away
  Prepare,      ///< finding the placements of each piece
  Reduce,       ///< removing placements that cannot be part of an assembly
  Assemble,     ///< searching for assemblies (taking them apart alongside)
  Disassemble,  ///< all assemblies found, the rest are being taken apart
  Stopping,     ///< asked to pause or abort, winding down
  Paused,
  Done,
  Error,
  /// A search that reports in its own way (STAGE_OTHER): the slide search
  /// of a sliding puzzle, the stacking search; see SolveProgress::searched.
  Other,
};

/// The move a sliding run's slide search has under way, has just made or
/// is about to make: what a pause now would lose and keep of it, and how
/// long it has left (SolveProgress::slideMove; the Solver's Pause
/// question). Worked out
/// by sliding::slideMoveEstimate from what the level search tells
/// (sliding::SlideMoveTell).
struct SlideMove {
  /// The move: the one under way; between two moves (part 0) the one just
  /// made (`made`) until the search has gone past its end, then the one to
  /// come. So a pause wished for the end of the level
  /// (SolveSession::pauseAtLevelEnd) is taken at the end of this move,
  /// whenever it is asked.
  std::uint64_t level = 0;
  /// Between two moves: move `level` is made and whole, and the search is
  /// at its end, not past it (it saves itself, writes sets to the disk,
  /// waits for its offload folder; then it looks whether to stop there).
  /// False while a move is under way, and once the search goes on to the
  /// next.
  bool made = false;
  /// How long the move has run: since it began, 0 between two moves. The
  /// move's own work: what the search does between two moves (its saves,
  /// the sets written, the wait for the offload folder) is in no move's
  /// (SolveProgress::slideLevelRunningMs counts from the end of the move
  /// before, as the moves' times kept with the problem do).
  std::uint64_t runningMs = 0;
  /// Whether a pause now cuts the move short: not between two moves, and
  /// not once every block of the move's last pass is taken and the merge
  /// into the visited sets beside it is whole (only its last merge is
  /// left). Continue goes on with a move cut from what the pause kept of it
  /// (kept), or makes it again from its start.
  bool cut = false;
  /// The work a pause now throws away (sliding::SlideMoveEstimate::lostMs):
  /// where it keeps the move's work, the few seconds of its flush (or, in
  /// the visited wait, that merge so far); where it cuts and keeps nothing
  /// (no work folder, the pass for the goal, a later pass of an end's first
  /// level after a carry), runningMs; else 0.
  std::uint64_t lostMs = 0;
  /// What a pause now keeps of the move, where it cuts it and keeps its
  /// work so far: that work's time (runningMs and what runs before this one
  /// did of it that this run went on from: their kept work, not work a
  /// pause or a drop let go) and about what it takes on the disk. None
  /// otherwise. The stop may still let it go: a disk too full for the save
  /// beside it, or a drop asked (solve.pause's dropMove).
  std::optional<sliding::SlideMoveKept> kept;
  /// The time to the move's end, when the engine can tell, and what it was
  /// worked out from (None with none). The save after the move is not
  /// counted. Never 0, and never told between two moves.
  std::optional<std::uint64_t> leftMs;
  sliding::SlideLeftFrom leftFrom = sliding::SlideLeftFrom::None;
  /// The arrangements of the level the pass under way has expanded, of the
  /// level's; both 0 between two moves.
  std::uint64_t done = 0;
  std::uint64_t total = 0;
  /// The pass under way, from 1, of how many the level is made in (1 of 1:
  /// made at once); both 0 between two moves.
  unsigned int part = 0;
  unsigned int parts = 0;
  /// As SolveProgress::slideCanWait and slidePauseAtEnd.
  bool canWait = false;
  bool pauseAtEnd = false;
};

/// A picture of a solve (solveProgress_c).
struct SolveProgress {
  /// The solve's state when the picture was taken: the one every other
  /// field goes with (the session's own state may have moved on since).
  SolveState state = SolveState::Idle;
  SolveStage stage = SolveStage::Idle;
  /// Milliseconds since this run started.
  std::uint64_t elapsedMs = 0;
  /// Milliseconds the problem has been solved for: this run and the ones
  /// before it (a continued solve, or a saved search).
  std::uint64_t usedMs = 0;

  /// Preparing and reducing: the piece at work (from 1) of how many.
  unsigned int piece = 0;
  unsigned int pieces = 0;
  /// Preparing and reducing: how far, finer than the piece (the reduce's
  /// pass, the placements checked, found, left and removed). All 0 in the
  /// other stages.
  PrepareProgress prepare;

  /// The assembly search: how far (0..1), search steps, threads (0 until
  /// it starts; a stacking run has none).
  float assemblyFraction = 0;
  std::uint64_t iterations = 0;
  unsigned int assemblerThreads = 0;

  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;

  /// The slide search under way: the arrangements it has visited, and how
  /// many moves deep it is (0 before its first level). What the
  /// original GUI showed ("Sliding search, 12 moves deep. Scanned 3,456
  /// arrangements.").
  std::uint64_t searched = 0;
  std::uint64_t searchDepth = 0;
  /// A stacking search: the stackings searched (found, for the Panex
  /// search) are `searched`, how many moves deep both ends together are
  /// `searchDepth`, and once the ends have met, how many moves of the path
  /// are traced back (the GUI's "Panex search, tracing the path. Traced N
  /// of M moves."). panexSearch: the run is on the Panex search, the Panex
  /// Solver's or the Stacking Solver's on a puzzle that search holds
  /// (panex::runsOnPanexSearch): it saves itself and traces its path.
  std::uint64_t searchTraced = 0;
  /// A sliding solve: how long each move deep of the slide search under way
  /// (or paused) took (Problem::getSlideLevelMs), and how long the move it
  /// is on has run so far (0 when no search is under way): what the
  /// Performance Analysis forecasts from (shapelogic/solve/slide_forecast.h).
  std::vector<std::uint64_t> slideLevelMs;
  std::uint64_t slideLevelRunningMs = 0;
  /// A sliding solve: the slide search of this run is taking up its saved
  /// search (SlideSearch::pickingUpSince) and searches no move yet, and
  /// for how long it has. The level that waited to go into the visited
  /// sets goes in beside the first move, told as that move's (slideMove:
  /// a pause there cuts the move, and lostMs counts the merge with it).
  bool slidePickingUp = false;
  std::uint64_t slidePickingUpMs = 0;
  /// A sliding solve: the part of the move under way that visits no
  /// arrangement, while one runs (SlidePhaseProgress: the visited count
  /// and the live preview stand still meanwhile), how far it has got
  /// (slidePhaseDone of slidePhaseTotal: arrangements, or bytes for
  /// Writing and Saving) and for how long it has run. None otherwise.
  sliding::SlidePhase slidePhase = sliding::SlidePhase::None;
  std::uint64_t slidePhaseDone = 0;
  std::uint64_t slidePhaseTotal = 0;
  std::uint64_t slidePhaseMs = 0;
  /// A sliding solve whose search kept a window of levels and whose two
  /// ends met (SlideHalfProgress): which half of the path it is making (1
  /// or 2; 0 while it makes none), of how many moves (0: not known before it
  /// is searched), how deep that half's
  /// search is, and for how long it has run. The search's depth stays
  /// where the ends met meanwhile.
  unsigned int slideHalf = 0;
  unsigned int slideHalfMoves = 0;
  std::uint64_t slideHalfDepth = 0;
  std::uint64_t slideHalfMs = 0;
  /// A sliding solve whose slide search was carried on as the relaxed
  /// puzzle's from a saved search that keeps every level
  /// (SlideCarryProgress): how deep the start end and the goal end were
  /// then, once this run (or the last, while paused) took such a search up;
  /// both 0 otherwise.
  std::uint64_t slideCarriedFrom[2] = {0, 0};
  /// While the switch to such a search writes the saved search's levels
  /// again: of slideRewriteLevels levels, slideRewriteWritten are written,
  /// and the one under way is level slideRewriteLevel of the start end
  /// (slideRewriteSide 0) or the goal end (1). slideRewriteLevels 0
  /// otherwise.
  unsigned int slideRewriteLevels = 0;
  unsigned int slideRewriteWritten = 0;
  unsigned int slideRewriteSide = 0;
  unsigned int slideRewriteLevel = 0;
  /// A sliding solve whose slide search makes the level under way in
  /// slideParts passes because the disk is short (SlidePartsProgress;
  /// SlideSettings::parts): level slidePartsLevel of the start end
  /// (slidePartsSide 0) or the goal end (1), the disk having had
  /// slidePartsFreeBytes free as it began, where making it at once would
  /// need about slidePartsNeedBytes. Each pass works out the level's moves
  /// again, so it takes about that many times as long. slideParts 0
  /// otherwise.
  unsigned int slideParts = 0;
  unsigned int slidePartsSide = 0;
  unsigned int slidePartsLevel = 0;
  std::uint64_t slidePartsFreeBytes = 0;
  std::uint64_t slidePartsNeedBytes = 0;
  /// A sliding solve whose slide search keeps a window of slideWindow
  /// levels, 4 or more (sliding::SlideWindowEdgeProgress; a full search
  /// switched by Free Disk and Continue keeps 4): the one-way repeats found
  /// in the window's oldest level over the whole search, slideWindowEdge.
  /// 0 says no repeat reached the window's edge; above 0, older repeats may
  /// go unseen, so a start with no solution might not end (the moves found
  /// are right). Told while the run is under way and once it stopped;
  /// slideWindow 0 for any other search.
  unsigned int slideWindow = 0;
  std::uint64_t slideWindowEdge = 0;
  /// A sliding solve whose slide search was made from a saved search that
  /// keeps every level (Efficiency mode's Continue) and has deleted that
  /// saved search, no longer needing it (sliding::SlideFreed): its folder
  /// and the bytes that freed on the disk. The folder empty until then, for
  /// any other solve, and once the solve is begun afresh or aborted.
  std::string slideFreedFolder;
  std::uint64_t slideFreedBytes = 0;
  /// The window of levels that saved search kept where it was a search with
  /// a window carried on as the relaxed puzzle's (the later relaxed switch:
  /// sliding::SlideFreed::window); 0 where it kept every level.
  unsigned int slideFreedWindow = 0;
  bool panexSearch = false;
  /// A sliding run: whether a pause could wait for the end of the level
  /// its slide search is making (SolveSession::canWaitAtLevelEnd), and
  /// whether one is asked for (SolveSession::pauseAtLevelEnd): the search
  /// goes on, and pauses at the level's end with nothing to search again.
  /// slidePauseAtEnd stays on while the run then stops there (stage
  /// Stopping, pausing); it is off once the pause is taken back, and with
  /// no run active. A search that already stops at a level's end for a
  /// save point and saves itself is told as searching and able to wait
  /// until it has come back: a pause asked for then is kept, and is that
  /// stop's as the search comes back.
  bool slideCanWait = false;
  bool slidePauseAtEnd = false;
  /// A sliding run whose slide search is making levels (not while it takes
  /// a saved search up, nor in the halves of a path, whose moves are not
  /// timed): the move under way. None otherwise.
  std::optional<SlideMove> slideMove;
  /// Stage Stopping: the stop is a pause (the solve is kept, to be
  /// continued), not an abort. A sliding run pausing at the end of its
  /// level as asked (slidePauseAtEnd) is in that stage from the level's end
  /// on, while its search saves itself.
  bool pausing = false;
  /// Stage Stopping with a slide search under way (slideStopping): until
  /// stopSaving it finishes the step it has under way (the level being
  /// merged cannot be cut short); then it writes its levels still in memory
  /// to its folder, stopBytes of stopTotalBytes, to be carried on. Before
  /// that, where a pause halted a move's expansion (sliding::
  /// SlideStopProgress): while stopFlushing, what its blocks reached,
  /// stopFlushBytes of stopFlushTotalBytes (bytes of keys), stopTotalBytes
  /// already the save's. stopMove is the move whose work so far the stop
  /// writes, 0 with none; stopDropped, that the pause was told to keep
  /// nothing of the move (SolveSession::dropMove).
  bool slideStopping = false;
  bool stopSaving = false;
  std::uint64_t stopBytes = 0;
  std::uint64_t stopTotalBytes = 0;
  bool stopFlushing = false;
  std::uint64_t stopFlushBytes = 0;
  std::uint64_t stopFlushTotalBytes = 0;
  std::uint64_t stopMove = 0;
  bool stopDropped = false;
  /// Stage Paused: the run paused at the save point it was asked for
  /// (SolveSession::pauseAtSavePoint) and for no other reason, so whoever
  /// asked saves and carries it on. False when it paused for anything
  /// else meanwhile (a pause, a slide search out of disk, a pause wished
  /// for the end of a level: pausedAtLevelEnd), which the user is to see.
  bool atSavePoint = false;
  /// Stage Paused: the sliding run paused at the end of the level its
  /// search was making, as SolveSession::pauseAtLevelEnd asked, and for no
  /// other reason: nothing is searched again when it is carried on.
  /// atSavePoint is false then, so that nobody who asked for a save point
  /// meanwhile carries on a solve the user paused. So it is of a run that
  /// a save point stopped while the pause was still wished for: asked for
  /// as the search already stopped at a level's end for the save point, or
  /// waiting for the next start's search, which the save point did not let
  /// begin (the run paused between two starts). False when it paused for
  /// anything else (a pause or an abort asked for as well, a slide search
  /// out of disk), and where the search could not save itself as it
  /// stopped at the level's end (it is searched again from the first move,
  /// or from the last save made while it ran; atSavePoint is false too,
  /// the pause being the user's).
  bool pausedAtLevelEnd = false;

  /// Taking apart: is it wanted, how many done, how many found and not
  /// done, by how many workers.
  bool disassembly = false;
  unsigned int disasmCompleted = 0;
  unsigned int disasmPending = 0;
  unsigned int disasmWorkers = 0;
  /// The take-aparts under way, the longest running first.
  std::vector<DisassemblyProgress> running;
  /// An assembly run (classic, Crowell; a sliding puzzle's run that does
  /// not search its starts too) assembling or taking apart: about how long
  /// a save point asked now (SolveSession::pauseAtSavePoint) would take to
  /// be reached. The assembly search stops at once and what it handed over
  /// is taken apart: each take-apart under way at the mean time of those
  /// finished in the solve's runs since Solve less the time it has run, but
  /// at least as long again as it has run, and each waiting at the mean, on
  /// the workers there are (drainEstimateMs). 0 with none under way or
  /// waiting, and for a run that takes nothing apart. None while fewer than
  /// kTimedTakeAparts have finished in the solve's runs and some are under
  /// way or waiting, while it prepares or is stopping, on a sliding run
  /// that searches its starts and a stacking run, and with no run active.
  /// What a save's brief save point is judged by (kBriefSavePointMs,
  /// SaveCopy::NoSavePoint).
  std::optional<std::uint64_t> savePointMs;

  /// The whole solve, 0..1; it does not go back during a run. An estimate
  /// while the assembly search runs. When all that is left is take-aparts
  /// of unknown length, overallKnown is false and the value only says how
  /// many of them are through.
  float overall = 0;
  bool overallKnown = true;
  /// The level at hand of the longest running take-apart, 0..1.
  float levelFraction = 0;

  /// Seconds still to go; negative when that cannot be told.
  double secondsLeft = -1;

  /// One line saying what is going on, for a status line (the original's
  /// text, word for word).
  [[nodiscard]] std::string activity() const;
};

/// The counts and times of a solve, for a debug statistics panel
/// (solveStats_c). Times are milliseconds of the current or last run.
struct SolveStats {
  SolveState state = SolveState::Idle;
  SolverType solver = SolverType::Classic;
  bool disassemblyEnabled = false;
  bool rotationsEnabled = false;
  unsigned int hardwareThreads = 0;
  unsigned int assemblerThreads = 0;
  unsigned int disasmWorkers = 0;
  std::uint64_t assembliesFound = 0;
  std::uint64_t solutionsFound = 0;
  /// Assemblies taken apart that do not come apart.
  std::uint64_t inseparable = 0;
  /// Search steps of the assembler.
  std::uint64_t iterations = 0;
  float assemblyProgress = 0;
  /// Assemblies waiting to be taken apart, and the most there were.
  unsigned int pending = 0;
  unsigned int peakPending = 0;
  /// Take-aparts finished.
  unsigned int disasmCompleted = 0;
  std::uint64_t elapsedMs = 0;
  std::uint64_t prepareMs = 0;
  std::uint64_t reduceMs = 0;
  std::uint64_t assemblyMs = 0;
  /// Time spent taking apart, summed over the workers.
  std::uint64_t disasmWorkMs = 0;
  std::uint64_t linearSearchMs = 0;
  std::uint64_t rotationSearchMs = 0;
  /// Taking apart what was left after the assembly search was through.
  std::uint64_t drainMs = 0;
  float avgDisasmSeconds = 0;
  /// What each take-apart under way is doing.
  std::vector<DisassemblyProgress> running;
};

}  // namespace sl
