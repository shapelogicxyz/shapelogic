// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The solve of one problem: preparing the search, the assembly runs, the
/// take-apart of each assembly found (a TakeApartPool beside the
/// search), the saved solutions with their order and limit, pause,
/// continue and abort, progress and statistics.
///
/// Ported from src/lib/solvethread.{h,cpp} (solveThread_c) and from the
/// parts of the original GUI that drove it: Solve, Prepare, Continue and
/// Abort (mainwindow_solve.cpp), the autosave pause and recordSearchStats
/// (mainwindow.cpp). A sliding puzzle is solved the way the solve thread
/// solved it: the assembler finds the start layouts, and each is searched
/// to the goal by the slide search (shapelogic/solve/sliding_search.h) instead of
/// taken apart (decision 0014); but where the solve thread searched a start
/// inside the assembler's callback, here the callback stops the assembler
/// at each start and the run searches it with the assembler idle, so that
/// the assembler's position can be saved while a start is searched
/// (SaveCopy). A stacking puzzle is solved the way the
/// solve thread's runStacking solved it: no assembler, one search from the
/// start stacking to the goal (the Panex search, shapelogic/solve/panex_search.h,
/// or findStackPath), which saves itself when it stops and carries on from
/// there (decision 0015). The rules are decisions 0004 and 0009: one
/// StopSource per run, nothing reset, the state written by one thread at a
/// time, threads from pools the session makes.

#include "shapelogic/base/error.h"
#include "shapelogic/base/file_lock.h"
#include "shapelogic/base/memory_share.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/solve/assembler.h"
#include "shapelogic/solve/disassembler.h"
#include "shapelogic/solve/search_sample.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_progress.h"
#include "shapelogic/solve/stack_search.h"
#include "shapelogic/solve/take_apart_pool.h"
#include "shapelogic/solve/solver_type.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace sl {

class Problem;
struct SlideCutTime;
class Puzzle;
class Separation;
class ThreadPool;
struct PendingAssembly;
namespace panex {
struct PanexSearch;
}

/// How the saved solutions are kept in order as they come (the solve
/// thread's sort method). The numbers are the original's SRT_ values.
enum class SolutionOrder : std::uint8_t {
  Unsorted = 0,   ///< in the order found, every solutionDrop-th kept
  Moves = 1,      ///< the most moves first (the original's default)
  Level = 2,      ///< the highest level first
  Rotations = 3,  ///< the most turns first
};

/// The most take-apart workers a solve is given
/// (SolveOptions::takeApartWorkers): more are held to it.
inline constexpr unsigned int kMaxTakeApartWorkers = 64;

/// What a solve does (the solve thread's PAR_ flags and its settings). May
/// change between the runs of a session (setOptions).
struct SolveOptions {
  SolverType solver = SolverType::Classic;
  /// Remove placements that can never be part of an assembly before the
  /// search (PAR_REDUCE).
  bool reduce = true;
  /// Mirrors and rotations kept, the thorough rotation check, strict
  /// colors (PAR_KEEP_MIRROR, PAR_KEEP_ROTATIONS, PAR_COMPLETE_ROTATIONS,
  /// PAR_STRICT_COLORS).
  MatrixOptions matrix;
  /// Take each assembly apart; only those that come apart are solutions
  /// (PAR_DISASSM).
  bool disassemble = false;
  /// Try 90 degree turns while taking apart (PAR_CHECK_ROTATIONS).
  bool checkRotations = false;
  /// Count only, keep no solutions (PAR_JUST_COUNT).
  bool justCount = false;
  /// A Tilted Square puzzle (decision 0045): the pieces may be turned over.
  /// Off, a piece is placed only in the four quarter turns in the tray's
  /// plane (MatrixOptions::partTransforms, so without the symmetry breaker:
  /// what the rotation filter does not drop is counted). No part on a
  /// puzzle without a tray.
  bool flipPieces = true;
  /// With `disassemble`: also keep the assemblies that do not come apart,
  /// without a disassembly, after every solution (not in the original).
  bool keepAssemblies = false;
  /// Keep only the summary of each take-apart (levels and moves), not the
  /// tree (PAR_DROP_DISASSEMBLIES).
  bool dropDisassemblies = false;
  /// Where a new solution goes in the saved list.
  SolutionOrder order = SolutionOrder::Moves;
  /// Keep at most this many solutions (0: all). Sorted, the best are kept;
  /// unsorted, or saved assemblies, are thinned out evenly.
  unsigned int solutionLimit = 10;
  /// Keep only every n-th solution (unsorted) or assembly; 0 is 1.
  unsigned int solutionDrop = 1;
  /// The threads of the solve, assembly and take-apart together; 0 for
  /// every hardware thread (the original without a thread limit). Clamped
  /// to kMaxThreads. With a limit and a take-apart, the two share it as
  /// takeApartThreads() says: a quarter take apart while the search runs
  /// beside them, all of them when the search waits for the take-aparts or
  /// is over.
  unsigned int threads = 0;
  /// Take-apart workers; 0 chooses (SHAPELOGIC_DISASM_WORKERS of the
  /// original). At most kMaxTakeApartWorkers.
  unsigned int takeApartWorkers = 0;
  /// The assembly search's switches: vectorSearch, kernels,
  /// vectorMemoryBudget. Its threads and pool are the session's.
  SearchOptions search;
  /// The take-apart's switches: levelThreads, levelThreadCostUs, analysis,
  /// maxDepth. Its rotations, solver and pool come from the fields above.
  DisassemblerOptions takeApart;
  /// A sliding puzzle's search: nested slides, high memory, where the
  /// search keeps its levels. A sliding run always keeps
  /// mirrored and rotated starts and matches colors strictly (the start
  /// locks), whatever `matrix` says; `disassemble` (the GUI's Find
  /// Solutions) searches each start to the goal; `checkRotations`,
  /// `dropDisassemblies`, `order` (a found path goes at the end) and the
  /// take-apart's settings play no part.
  sliding::SlidingOptions sliding;
  /// A stacking puzzle's search: its solver, high memory, its own autosave,
  /// where a Panex search is saved. A stacking run has no assembler:
  /// `disassemble` (Find Solutions) or `justCount` must be on, and of the
  /// rest only `justCount` and `threads` play a part.
  stacking::StackingOptions stacking;
  /// Where the program's user sets the memory and disk sliding and
  /// stacking searches may take ("Settings ▸ Solver"), for the notes of a
  /// search that ran out of them; empty: the notes suggest Enable High
  /// Memory, as the original's did.
  std::string settingsPlace;
  /// The memory the sliding and stacking searches of every solve running
  /// at once share (decision 0028): a sliding run that takes apart and a
  /// stacking run hold a lease on it while they run, and their searches
  /// fill only their share. Null: each search has the memory its own
  /// options give it (the CLI, the Python module).
  std::shared_ptr<MemoryShare> memoryShare;
};

/// A Tilted Square puzzle's pieces kept face up (SolveOptions::flipPieces
/// off, decision 0045): for each part of `problem`, the transformations
/// that only turn it in the tray's plane, the quarter turns about the
/// layers' axis (MatrixOptions::partTransforms).
[[nodiscard]] std::vector<std::uint64_t> trayPlaneTurns(const Puzzle& puzzle,
                                                        const Problem& problem);

/// Whether a problem's stored solver settings let a tilted tray's pieces be
/// turned over: the Solver's Pieces may be turned over (`flipPieces`), true
/// when it is not stored. The CLI's default, as the Solver's.
[[nodiscard]] bool storedFlipPieces(const Problem& problem);

/// Whether a problem's stored solver settings have the other tilts of a
/// tilted tray tried once its solve has finished (decision 0056): the
/// Solver's Also try other tilts (`otherTilts`), true when it is not stored.
[[nodiscard]] bool storedOtherTilts(const Problem& problem);

/// How a problem's assembly matrix is built and which solver assembles it:
/// what every program that solves works out the same way (solveSetup).
struct SolveSetup {
  MatrixOptions matrix;
  SolverType solver = SolverType::Classic;
};

/// What the user chose that solveSetup's rules read.
struct SetupFlags {
  /// A sliding puzzle: a piece with neither a start nor a goal may be
  /// placed in any quarter turn, and mirrored
  /// (SlidingOptions::anyOrientation, mirroredOrientations).
  bool anyOrientation = false;
  bool mirroredOrientations = false;
  /// A Tilted Square puzzle: the pieces may be turned over
  /// (SolveOptions::flipPieces); empty: as the problem stores it
  /// (storedFlipPieces).
  std::optional<bool> flipPieces;
};

/// The matrix options and the solver a solve of `problem` uses, from the
/// caller's own (`base`, `solver`): the one place the rules are written
/// (cleanup item 15.2; the session, the CLI, the assembly explorer and
/// the Python module each had a copy, and the last two lacked the tray's).
/// - A sliding puzzle: Classic's assembler; mirrored and rotated starts
///   kept, without the thorough rotation check; the pieces held to their
///   starts by the start marks (the start locks, with the parts that are
///   free), or, on the older model, colors matched strictly; and each
///   piece only as drawn, or as `flags` allow (sliding::partTransforms).
/// - A Tilted Square puzzle whose pieces stay face up: each piece only in
///   the turns in the tray's plane (trayPlaneTurns).
/// - Any other: `base` and `solver` as given.
/// A session applies it as each run starts (SolveSession), with its
/// options' flags.
[[nodiscard]] SolveSetup solveSetup(const Puzzle& puzzle, const Problem& problem,
                                    MatrixOptions base, SolverType solver,
                                    const SetupFlags& flags);

/// What start(), prepare() and resume() are refused with (IoError) while
/// another solve of the same problem works in its search folders: a copy
/// of the problem in this program, or the problem in another one
/// (decision 0035).
inline constexpr std::string_view kSolvedElsewhere =
    "another solve of this problem is under way (a copy of the problem, another window, or "
    "shapelogic_cli): pause it or let it finish first";

/// A sliding or stacking run that paused before its search began because
/// the folder the search keeps its files in could not be written (a drive
/// that is gone, a folder without write access).
struct FolderFailure {
  /// The folder (SlidingOptions::workDir or StackingOptions::workDir).
  std::string folder;
  /// What was wrong with it (folderWriteError).
  std::string reason;
};

/// The solutions of a sliding run's searches of the relaxed puzzle
/// (SlidingOptions::relaxed), each the relaxed puzzle's path replayed on the
/// board (SlideSearch::relaxedMoves, addedMoves): for the solver's note, which
/// says a solution may be up to the moves added longer than the shortest.
struct SlideRelaxedPaths {
  /// How many times a solution so made was kept (one that takes the place
  /// of a longer path to the same ending counts again).
  unsigned int paths = 0;
  /// Of the one with the most moves added: its relaxed moves (D) and the
  /// moves added (r), so the board's fewest are between D and D + r.
  unsigned int relaxedMoves = 0;
  unsigned int addedMoves = 0;
  /// Of that one, where its search was carried on as the relaxed puzzle's
  /// from a paused search of the board (SlideSearch::carriedFrom): the move
  /// it was carried on from, both ends' cuts together; D is then H, the
  /// moves at its meeting, which the board's fewest are no fewer than but
  /// which are not the relaxed puzzle's fewest. 0 otherwise.
  unsigned int carriedFrom = 0;
};

/// Why a pause was asked for (SolveSession::pause): what the log says of a
/// slide search's move that the pause cut short.
enum class PauseReason : std::uint8_t {
  Asked,     ///< by the user, or by whoever drives the solve
  Shutdown,  ///< the computer shuts down or the user logs out: "cut short at shutdown"
};

/// Why a run ended in the Error state.
struct SolveFailure {
  /// The preparation (createMatrix) or the saved position failed: what it
  /// was, and errorParam() (a piece, a number of units). None for an
  /// internal error.
  AssemblerError assembler = AssemblerError::None;
  int param = 0;
  /// The original's message for the assembler error, or what the internal
  /// error (an InternalError, a broken invariant) said.
  std::string message;
  /// Where an InternalError was raised; empty for other errors.
  std::string file;
  int line = 0;
};

/// A problem whose solve is running, as a file holds it (the save copy):
/// what SolveSession::saveCopy() gives at one moment while the run goes
/// on, so that a puzzle file can be saved without pausing the solve. The
/// problem it names is always one a file can hold and a later Continue
/// can carry on without losing or repeating anything: never a state
/// Solving without its position.
struct SaveCopy {
  /// What the copy is of.
  enum class Kind : std::uint8_t {
    /// No run is active: the problem itself is what a save writes.
    None,
    /// No run is active, and the last one paused at a save point and for
    /// nothing else (SolveProgress::atSavePoint): the problem itself, the
    /// solve as it stands now.
    Now,
    /// A sliding run that searches (Find Solutions), from the first start
    /// it searches on: the solve as it stands, its search as of the last
    /// move it finished. The assembler's position, the starts still to
    /// search (the one under search first), the solutions and counts so
    /// far, the moves' times; what a pause now would leave, but for the
    /// time.
    Move,
    /// The solve as the run found it: at its last pause or save point.
    SavePoint,
    /// A stacking run: the problem as before the run (the search is its
    /// folder's, and is carried on from there).
    BeforeRun,
    /// Without the solve: the problem as it was before this Solve (the
    /// results of an earlier solve with it), the run having no save point
    /// behind it yet.
    Left,
  };
  /// Why the copy of an assembly run (classic, Crowell; a sliding puzzle's
  /// run that does not search its starts too) is of no save point taken
  /// for the save, a brief one: for the words of whoever saves.
  /// saveCopy() sets it on a SavePoint or Left copy of such a run, by
  /// noSavePointWhy from the estimate the progress tells
  /// (SolveProgress::savePointMs); None on every other copy.
  enum class NoSavePoint : std::uint8_t {
    None,       ///< nothing to say
    Long,       ///< a save point now would take kBriefSavePointMs or more
    Unknown,    ///< how long one would take is not known
    Overran,    ///< one was asked for and is not reached yet
    Preparing,  ///< the run has not begun to search
  };

  Kind kind = Kind::None;
  /// The problem to write in the place of the session's: its definition
  /// with the solve as the kind says. Null for None and Now, where the
  /// problem itself is written; the caller keeps the owner from starting a
  /// run until it has. Never changed once given (a Left one is shared with
  /// the session, which keeps it while the run goes on).
  std::shared_ptr<const Problem> problem;
  /// Move: the last move the search under way finished (0: it has begun
  /// with none); empty while that search has not told where it stands (it
  /// takes its saved search up), the copy then being the solve as the
  /// searches before it left it.
  std::optional<std::uint64_t> move;
  /// With a run active: how long it has been going, which for SavePoint,
  /// BeforeRun and Left is how old the copy is. 0 otherwise.
  std::uint64_t ageMs = 0;
  /// What the problem written counts, where it knows (0 otherwise): the
  /// assemblies and the solutions found, and the solutions in its list.
  std::uint64_t assemblies = 0;
  std::uint64_t solutions = 0;
  std::uint64_t saved = 0;
  NoSavePoint why = NoSavePoint::None;
};

/// A save point of an assembly run is brief, and worth stopping the run
/// for to save it as it stands, when it is estimated to take less than
/// this (3 minutes; SolveProgress::savePointMs): the bound of the app's
/// Save, and what SaveCopy::NoSavePoint::Long says the estimate was not
/// under.
inline constexpr std::uint64_t kBriefSavePointMs = 180'000;

/// Why a save copy of an assembly run under way is of no save point taken
/// for the save (SaveCopy::why): Preparing while the run prepares (it has
/// no save point to give); Overran where one was asked for and is not
/// reached yet; else from `estimateMs`, how long one would take now (the
/// number SolveProgress::savePointMs tells): Unknown with none, Long at
/// kBriefSavePointMs or more, None under it (one would have been brief).
[[nodiscard]] SaveCopy::NoSavePoint noSavePointWhy(bool preparing, bool asked,
                                                   std::optional<std::uint64_t> estimateMs);

/// The solve of one problem, across all its runs.
///
/// The owner calls start(), prepare(), resume(), abort(), wait() and
/// setOptions() (one at a time, from one thread or under its own lock);
/// pause(), pauseAtSavePoint(), pauseAtLevelEnd(), canWaitAtLevelEnd(),
/// state(), progress(), stats(), failure(), setLiveSort(), readProblem(),
/// saveCopy() and saveSoon() may be called from any thread at any time. A
/// run works on a thread of the session's own; the session makes the pools
/// its searches take threads from (the assembly search's, and one the
/// take-aparts spread their levels over), and the take-apart workers.
///
/// While a run is active the session writes the problem (counts,
/// solutions, the pending assemblies, the saved position) and the shapes'
/// hotspots (a moved one is reset as a run starts, before the matrix is
/// made); others read the problem
/// only through readProblem(), and nobody edits the puzzle but to add a
/// problem (which moves no other). The puzzle and the problem must outlive
/// the session and stay where they are. A file saved meanwhile writes the
/// problem from saveCopy(), never from the problem itself.
///
/// A pause keeps everything but the level a slide search was making
/// (pause()): assemblies queued or under way go back to the problem's
/// pending list, the assembler's position is written into the problem (so
/// that the puzzle can be saved), and the next run carries on in memory
/// with the same assembler. A problem loaded with a position a
/// run cannot carry on from ends in Error (CannotRestoreInterrupted) and
/// keeps what it held (decision 0041); a solve begun anew starts from scratch.
class SolveSession {
 public:
  /// A session for `problem` of `puzzle`; nothing runs yet. If the problem
  /// holds a paused solve (from a file), resume() carries it on.
  SolveSession(Puzzle& puzzle, Problem& problem, SolveOptions options = {});
  /// Pauses a running solve and waits for it (the original's destructor):
  /// what it was doing is kept in the problem.
  ~SolveSession();

  SolveSession(const SolveSession&) = delete;
  SolveSession& operator=(const SolveSession&) = delete;

  /// The options of the next run.
  [[nodiscard]] const SolveOptions& options() const { return options_; }
  /// Sets the options of the next run; not while a run is active.
  Result<void> setOptions(const SolveOptions& options);
  /// Why resume() with these options would not carry the paused solve on:
  /// a sliding solve paused here whose searches are saved, and options
  /// that name another search than its last run's (the nested slides, the
  /// vertical moves, the orientations, the optimized paths' grid). Such a
  /// run would find nothing saved under its own name and search from the
  /// first move, with the saved search left where it is. Empty when the
  /// options carry it on, when nothing is saved, and for any other solve.
  /// The owner asks before setOptions(); not while a run is active.
  [[nodiscard]] std::string resumeRefusal(const SolveOptions& options) const;
  /// The sliding options of the last run of a sliding solve paused here
  /// (those resumeRefusal compares with; sliding::foundSaved tries them
  /// first); none for any other solve, and unless paused.
  [[nodiscard]] std::optional<sliding::SlidingOptions> pausedSlideOptions() const;

  /// Solves from the start: drops what the problem holds of earlier
  /// solving (Solve in the original). Not while a run is active.
  Result<void> start();

  /// Drops what the problem holds, prepares the search (the matrix, reduce)
  /// and pauses (Prepare in the original): the position is in the problem.
  /// A stacking search has nothing to prepare (Unsupported).
  Result<void> prepare();

  /// Carries on (Continue in the original): a paused run, a problem that
  /// holds a saved position, or an unsolved problem from the start. A
  /// solved problem (or one whose solve was edited away) has nothing to
  /// carry on from: start() solves it again. After an Error it tries
  /// again.
  Result<void> resume();

  /// Asks the run to pause where it can be continued: the assembly search,
  /// the take-aparts under way and the queue stop, and nothing of them is
  /// lost. A sliding run's level search is cut short in the level it is
  /// making, unless only that level's last merge is left: the search is
  /// saved at its last whole level, and the level is made again from its
  /// start when the solve is carried on (the log says which move was cut,
  /// and after how long: `why` is told with it). pauseAtLevelEnd() pauses
  /// without that loss. Does not wait. Any thread.
  void pause(PauseReason why = PauseReason::Asked);

  /// Asks a sliding run's pause to keep nothing of the move under way
  /// (SLIDE-PAUSE-KEEP-WORK-PLAN D.7: the app's Drop This Move and Quit
  /// Now): the flush of what its blocks reached ends, and the search is
  /// saved at its last whole move, as a pause saved it before group D
  /// (sliding::SlideSearch::dropKept); once the work is written, nothing
  /// changes. Stops nothing by itself (pause() does; ask this first). A run
  /// with no sliding search under way, or one stopping for an abort, keeps
  /// nothing anyway. For the run under way only. Any thread.
  void dropMove();

  /// Asks a sliding run to pause at the end of the level its search is
  /// making (`on`), or takes that back (`on` false): the search goes on,
  /// and as the level ends it stops there, saved, as at a save point, with
  /// nothing to search again; the run then ends Paused and says so
  /// (SolveProgress::pausedAtLevelEnd), never atSavePoint, so nobody who
  /// asked for a save point carries it on. Until the level ends the wish
  /// is only kept here (SolveProgress::slidePauseAtEnd) and taking it back
  /// leaves the run as if it had never been asked; once the level has
  /// ended the run is pausing (stage Stopping) and taking it back changes
  /// nothing. It lasts for the run: where the search ends by itself first
  /// (the goal found, a start with no solution) it waits for the end of the
  /// first level of the next start's search, and it goes with the run when
  /// that ends for another reason (finished, out of disk at that level's
  /// end, failed). pause() and abort() meanwhile win, as ever: the pause
  /// cuts the level short.
  ///
  /// A run that stops at a save point somebody else asked for
  /// (pauseAtSavePoint) while the wish is kept has stopped as wished, with
  /// nothing cut: the wish is taken there, and the run is the user's pause,
  /// not the save point's. That is a wish asked for while the search
  /// already stops at a level's end for the save point and saves itself
  /// (the run is told as searching and able to wait until the search has
  /// come back, and the wish can be taken back until then), and a wish
  /// that waits for the next start's search as the assembly search stops at
  /// the save point before it finds that start. Where the search could not
  /// save itself as it stopped at the level's end (SlideSearch::
  /// savedAsStopped off), it is searched again from the first move, or
  /// from the last save made while it ran: the run is paused, the user's
  /// (never atSavePoint), and does not say pausedAtLevelEnd.
  ///
  /// Refused: Unsupported for a puzzle that is not a sliding one;
  /// InvalidState with no run active; and, for `on`, Unsupported where the
  /// run cannot wait (canWaitAtLevelEnd), a wish already kept being left as
  /// it is. Does not wait. Any thread.
  Result<void> pauseAtLevelEnd(bool on);

  /// Whether pauseAtLevelEnd(true) would be taken now: a sliding run whose
  /// slide search is making levels with a save point at each one's end,
  /// which is the level search with a work folder (SlidingOptions::workDir),
  /// from the moment it tells its depth (its saved search taken up, a
  /// switch from a saved search done) until the search of its start ends,
  /// the halves of a path once the two ends of a search with a window met
  /// included (each is a search with level ends of its own), and the search
  /// from the start alone like any other. Not while the run prepares,
  /// finds its next start, takes a saved search up or switches one; not for
  /// a search without a work folder or over text keys, which have no save
  /// point and run to their end; not for a run that only counts the
  /// starts; and not once the run is stopping (a pause or an abort asked
  /// for, or the pause at the level end taken). Any thread.
  [[nodiscard]] bool canWaitAtLevelEnd() const;

  /// Asks the assembly search alone to pause, at a point where the solve
  /// can be saved; the take-aparts under way and queued finish first, then
  /// the run is Paused with its position in the problem (the autosave
  /// pause, stopSoft in the original). The owner then saves the puzzle and
  /// calls resume(). A sliding run's level search stops at the end of the
  /// level it is on (SlideSearch::savePoint), saved in its folder, with
  /// its start kept for the next run: no level is cut short, so however
  /// often a save point is asked for the search gets further each run. A
  /// run that paused here and for no other reason says so
  /// (SolveProgress::atSavePoint). Only while assembling or taking apart;
  /// otherwise nothing happens (the next autosave will do). Nothing
  /// happens on a stacking run either: its search saves itself (the GUI
  /// did not autosave stacking solves). Does not wait. Any thread.
  void pauseAtSavePoint();

  /// Stops a running solve and throws away everything of it: the results,
  /// the paused state and the saved position, and a stacking search's
  /// saved search (Abort in the original); the problem is unsolved and the
  /// session Idle. Waits for the run to end.
  ///
  /// But for one run: a sliding solve carried on in Efficiency mode after a
  /// pause while a search of it that keeps every level is saved (the switch
  /// to the window of levels, Continue with efficiency and windowFromSaved,
  /// or the search it made, carried on). An abort of that run, while it is
  /// active, cancels only the search with the window (the switch, or the
  /// search carried on, with what it saved) and keeps the search that keeps
  /// every level as it was: the solve stays Paused with its start pending,
  /// as the run would leave it after a pause, and the note says so
  /// (docs/SLIDE-RELAXED-SWITCH-PLAN.md: a problem paused without a uid
  /// keeps its saved searches' names only while it is paused). An abort of
  /// a solve that is paused, with no run active, throws everything away as
  /// ever, the search that keeps every level too.
  void abort();

  /// Waits until the run (if any) has ended.
  void wait();

  /// The state of the solve. Any thread.
  [[nodiscard]] SolveState state() const { return state_.load(); }

  /// Why the last run ended in Error; empty otherwise. Any thread.
  [[nodiscard]] std::optional<SolveFailure> failure() const;

  /// What the last run of a sliding solve has to say once it is through:
  /// whether a missing solution is proven or the search gave up at a limit
  /// (the solve thread's solver note, slidingSummary); for a stacking solve
  /// why there is no solution, or where a paused search stands (the solve
  /// thread's notes of runStacking); empty otherwise. Any thread.
  [[nodiscard]] std::string note() const;

  /// Why the last run paused before its search began: the search's folder
  /// could not be written; empty otherwise. Continue tries again. Any
  /// thread.
  [[nodiscard]] std::optional<FolderFailure> folderFailure() const;

  /// The folders the run under way uses (solve.searchFolders): engaged
  /// while a run is active that holds the lock of the problem's search
  /// folders (decision 0035: then every saved search of the problem is the
  /// run's too), with what its slide searches told so far
  /// (SlideFolderUse; none yet for a stacking run, whose folder is the
  /// problem's one). The answer grows as the run goes on: a sliding run
  /// names a start's folder once its search of that start begins. Any
  /// thread.
  [[nodiscard]] std::optional<sliding::SlideFolderUse::Folders> foldersInUse() const;

  /// Why the last run of a sliding solve paused on a start whose search
  /// stopped, saved, before a level that would not fit its disk: the sizes,
  /// and whether the offload folder would let it go on (decision 0054:
  /// SlideSearch::diskStop), while the solve is paused. None otherwise,
  /// and once another run begins. Any thread.
  [[nodiscard]] std::optional<sliding::SlideDiskStop> slideDiskStop() const;

  /// Whether the last run of a sliding solve paused on a start whose saved
  /// search could not be read back (it is kept, decision 0041): Continue
  /// tries it again. Any thread.
  [[nodiscard]] bool slideSavedUnread() const {
    return slide_.savedUnread.load(std::memory_order_acquire);
  }

  /// Whether an abort now would keep the paused search that keeps every
  /// level which the run's search carries on in Efficiency mode, as the
  /// run's end would judge it (abortKeepsFull): a run under way whose
  /// search carries such a saved search on, that search still saved as one
  /// (not deleted by the search made from it). False otherwise. Any thread;
  /// it reads that search's state from the disk.
  [[nodiscard]] bool slideAbortKeepsPaused() const;

  /// The solutions of the sliding solve's runs that are relaxed paths
  /// replayed on the board (as the starts met, counted since Solve). Any
  /// thread.
  [[nodiscard]] SlideRelaxedPaths slideRelaxedPaths() const;

  /// Where the solve stands. Any thread; the overall figure never goes
  /// back during a run, whoever asks.
  [[nodiscard]] SolveProgress progress() const;

  /// The counts and times of the current or last run. Any thread.
  [[nodiscard]] SolveStats stats() const;

  /// Asks the searches of the run for a picture of where they are (a live
  /// preview): the slide or stacking search, or a take-apart under way,
  /// puts one the next time it can; takeSample() has it then. The
  /// assembly search gives none. Any thread.
  void requestSample() noexcept { sample_.request(); }

  /// The newest picture asked for with requestSample(), if one has come
  /// since the last call. Any thread.
  [[nodiscard]] std::optional<SearchSnapshot> takeSample() { return sample_.take(); }

  /// The lines for the application's log since the last call, oldest
  /// first: what the slide searches told of carrying a saved search on,
  /// starting one again, stopping short of the end, and how each start
  /// layout's search ended. Any thread.
  [[nodiscard]] std::vector<LogLine> takeLog();

  /// Keeps the saved solutions sorted by Problem::sortSolutions(method) as
  /// they come (a sort chosen while solving stays applied); -1 is off. Any
  /// thread.
  void setLiveSort(int method) { liveSort_.store(method, std::memory_order_relaxed); }

  /// Calls f(problem) while nothing writes the problem, and returns what f
  /// returns: how a running solve's results are read (the original's
  /// SolutionsLock). f must not call into the session.
  template <class F>
  decltype(auto) readProblem(F&& f) const {
    const std::lock_guard<std::mutex> lock(resultsMutex_);
    return std::forward<F>(f)(std::as_const(problem_));
  }

  /// The problem as a file saved now holds it, the run going on
  /// (SaveCopy): nothing stops, and the run is held up no longer than a
  /// bounded part of the copy takes (the saved solutions are copied a
  /// part at a time, the run writing between the parts; what the copy
  /// says is one moment's all the same).
  /// - No run active: None, or Now after a run that paused at a save
  ///   point; the caller writes the problem itself.
  /// - A sliding run that searches (Find Solutions), from the first start
  ///   it searches (one a pause or a save point left waiting, or the first
  ///   the assembler finds) to its end: Move, the solve as it stands (what
  ///   pause() would leave now, the level under way not counted, with the
  ///   run's time so far). Every start is searched with the assembler
  ///   stopped, so its position is in hand: also for the first start of a
  ///   fresh Solve, the usual long search of one start.
  /// - A sliding run before that (it prepares, or its assembler looks for
  ///   the first start), one that only counts or keeps the starts, and an
  ///   assembly run: SavePoint, the problem as the run's launch found it,
  ///   where that was a solve with its position (a Continue after a pause
  ///   or a save point, or of a file's solve): exactly what a save before
  ///   the launch would have written, the solutions in their order then,
  ///   whatever the run has thinned out, replaced or sorted since. Left
  ///   where the launch dropped an earlier solve or found none (Solve,
  ///   Prepare, a Continue that starts over): the problem as it was before,
  ///   whole.
  /// - A stacking run: BeforeRun, the problem as the launch found it.
  /// - A run that is being aborted or has failed, its results gone
  ///   already: Left, the problem as it is by then.
  /// A SavePoint or Left copy of an assembly run says why it is of no save
  /// point taken for the save (SaveCopy::why, noSavePointWhy, from the
  /// estimate progress().savePointMs tells). Any thread.
  [[nodiscard]] SaveCopy saveCopy() const;

  /// A puzzle file was saved from saveCopy() while a sliding run searches:
  /// the search under way saves itself at the end of the level it is
  /// making (SlideSearch::saveSoon), without stopping, so that its folder
  /// holds it at least as far as the file says and a crash after the save
  /// loses little. Nothing on a run of another kind or with none active;
  /// a search that does not save itself as it runs (no work folder, text
  /// keys) is as it was. Does not wait. Any thread.
  void saveSoon();

 private:
  /// The tests' seam: hands assemblies to a run's callback without a run,
  /// as the original's tests called the solve thread's callback.
  friend struct SolveSessionTestAccess;

  /// Whether files can be written in a search's folder (none: yes); when
  /// not, folderFailure() says why. On the run's thread.
  bool folderWritable(const std::string& folder);

  /// How lockSearches ended.
  enum class SearchesLock : std::uint8_t {
    NoFolders,  ///< The solve has no search folders named by the problem.
    Ours,       ///< No other solve holds them: a run may work in them.
    Busy,       ///< Another solve holds them.
  };

  /// Takes the lock of the problem's search folders into `lock` (decision
  /// 0035): a sliding solve that searches and a stacking solve the Panex
  /// search takes work in folders named by the problem, where a second
  /// solve of it would carry on, overwrite and delete the first one's
  /// files. Busy when another solve holds it, in this program or another;
  /// NoFolders when the solve has no such folder; Ours otherwise, `lock`
  /// left empty when the lock cannot be taken (its file cannot be made, and
  /// folderWritable then says why the run cannot begin, or the folder's
  /// file system has no locks): the run works in the folders all the same.
  [[nodiscard]] SearchesLock lockSearches(FileLock& lock) const;

  /// The end of a run, on its thread: the lock of the search folders goes
  /// before the state says the run is over, so that whoever sees it over
  /// can start a solve of the problem at once.
  void leave(SolveState state);

  /// What a run was asked to do and the options it runs with.
  struct Plan {
    SolveOptions options;
    bool prepare = false;      ///< build the search before assembling
    bool prepareOnly = false;  ///< and pause after that
    /// What the assembly search polls: the run's stop and the save points.
    StopToken assemblyToken;
  };

  /// What happens to an assembly found (the solve thread's SOL_ values).
  enum class Action : std::uint8_t {
    CountAssemblies,
    SaveAssemblies,
    CountSolutions,
    SaveSolutions,
  };

  /// What the progress figures are timing (phase_e).
  enum class Phase : std::uint8_t { None, Prepare, Reduce, Assemble, Drain };

  enum class Mode : std::uint8_t { Start, Prepare, Resume };

  Result<void> launch(Mode mode);
  Result<void> launchStacking(Mode mode);
  /// What every run, of either kind, starts from: a new stop, no failure,
  /// the run's counts and clocks at zero. Under controlMutex_ with no run
  /// active; the kind's own resets stay in launch and launchStacking.
  void resetRun(const SolveOptions& o, Plan& plan);
  void joinRunner();
  void dropAssembler();

  // the run, on the session's thread
  void run(const Plan& plan);
  bool prepareSearch(const Plan& plan);
  void assembleAndTakeApart(const Plan& plan);
  void endRun(RunEnd end);
  void runStacking(const Plan& plan);
  void endStackingRun(bool stopped);
  void failRun(const std::exception_ptr& error);
  // the run's stop, read by the run's threads (it does not change while a
  // run is active)
  [[nodiscard]] StopToken runToken() const;
  // the run's drop of the move a pause would keep (dropMove; the run's own
  // thread)
  [[nodiscard]] StopToken dropToken() const;
  [[nodiscard]] bool runStopRequested() const;
  [[nodiscard]] StopKind runStopKind() const;
  // the assembly search's stop (the save points), and whether a save
  // point, and no pause or abort, was asked for
  [[nodiscard]] StopToken assemblyToken() const;
  [[nodiscard]] bool savePointRequested() const;

  // the sliding flow's parts (solve_session_sliding.cpp): of launch, under
  // controlMutex_ with no run active (the problem's holes and the grid,
  // then the counts and flags a run starts from); the note at the run's
  // end (on the run's thread); what progress() tells of the slide searches
  void prepareSlideRun(const SolveOptions& o);
  void resetSlideRun(Mode mode);
  void noteSlideRun(const SolveOptions& o);
  /// Whether an abort that ends this run keeps the saved search that keeps
  /// every level which the search it stopped carries on from (SlideRun::
  /// keptFull: still there, still such a search), its start still pending;
  /// under resultsMutex_.
  [[nodiscard]] bool abortKeepsFull() const;
  /// The part of it that holds while the run goes on: the run's search
  /// carries such a saved search on, and it is still saved as one. Under
  /// resultsMutex_.
  [[nodiscard]] bool keptFullSaved() const;
  /// abort() after a run that ended on such an abort: what is left of the
  /// search with a window goes, the note says what Abort did.
  void abortKeptFull();
  /// On the run's thread, as a slide search of `start` begins (`begins`) or
  /// ends with `outcome`: SlideRun::keptFull follows the searches carried
  /// on from a saved search that keeps every level.
  void trackCarried(const Assembly& start, bool begins, sliding::SlideOutcome outcome);
  /// On the search's thread (SlideSearch::onFreed): the run's slide search
  /// deleted the saved search it was made from, or kept what it found in
  /// its place: for the progress and the run's note.
  void onSlideFreed(const sliding::SlideFreed& freed);
  /// On the search's thread (SlideSearch::onLevelEnd), as a level of the
  /// run's slide search is whole and right before the search looks at its
  /// save point: a pause wished for the end of the level (pauseAtLevelEnd)
  /// becomes the save point's request here, and only here, so that it can
  /// be taken back until now and no token is ever reset (decision 0004).
  void onSlideLevelEnd();
  /// On the run's thread, where the run stops at a save point (a slide
  /// search of it has come back stopped there, or the run ends there): a
  /// pause still wished for the end of a level is taken here, the run
  /// having stopped with nothing cut as it was wished to, whoever asked
  /// for the save point. Under runMutex_: a call of pauseAtLevelEnd that
  /// found the run able to wait has kept its wish before this looks, and
  /// none can be kept after it (no search of the run makes levels then).
  /// Whether the pause at the level's end is the run's, taken now or
  /// before.
  [[nodiscard]] bool takeLevelEndAtSavePoint();
  /// canWaitAtLevelEnd(), under runMutex_.
  [[nodiscard]] bool canWaitLocked() const;
  /// A run with options `o` on this puzzle searches its starts' moves (a
  /// sliding puzzle's Find Solutions): its save point is its slide
  /// search's, at the end of a move, and its save copy is of the search as
  /// of its last finished move. Any other run but a stacking one is an
  /// assembly run (a sliding puzzle's Assemble Only or count too).
  [[nodiscard]] bool slideSearches(const SolveOptions& o) const {
    return sliding_ && o.disassemble && !o.justCount;
  }
  /// How long a save point of the assembly run under way would take now
  /// (SolveProgress::savePointMs; drainEstimateMs of the run's take-aparts,
  /// by the mean of those finished in the solve's runs since it began, 0
  /// for a run that takes none apart: a sliding puzzle's that does not
  /// search its starts too); none for a sliding run that searches its
  /// starts (slideSearches) or a stacking run, one that prepares or is
  /// stopping, with no run active, and before the run's take-aparts have
  /// begun. Under runMutex_, `st` the state read.
  [[nodiscard]] std::optional<std::uint64_t> savePointEstimateLocked(SolveState st) const;
  /// On the run's thread, of a slide search that stopped: the log's line of
  /// the move a pause cut short and how long it had run (nothing else
  /// keeps that time: only moves that end are timed), or of the pause at
  /// the move's end that was asked for (of a search saved as it stopped:
  /// SlideSearch::savedAsStopped). Nothing of an abort, of a search that
  /// is not saved, nor of a save point alone, after which the run is
  /// carried on.
  void logSlidePause(const sliding::SlideSearch& search);
  /// Under resultsMutex_, of a slide search that came back: a pause that
  /// cut the move under way short keeps the move's time so far on the
  /// problem (Problem::getSlideCut), added to the move's time once a later
  /// run makes it, and the time held in the work its save kept of it
  /// (SlideCutTime::keptMs).
  void keepSlideCut(const sliding::SlideSearch& search);
  /// Under resultsMutex_: the cut time the problem would keep if the move
  /// being timed were cut at `at` (the problem's own where none is).
  [[nodiscard]] SlideCutTime slideCutAt(std::chrono::steady_clock::time_point at) const;
  /// Of progress(): what the slide search tells of itself. `timing`: a
  /// move of it is being timed (SlideRun::levelTiming), so that
  /// p.slideLevelRunningMs is the move under way's; `earlierMs`, the time
  /// held in the work runs before this one kept of that move (the
  /// problem's cut time's keptMs).
  void slidingProgress(SolveProgress& p, SolveState st, bool stopping, bool timing,
                       std::uint64_t earlierMs) const;

  // The save copy (saveCopy), all under resultsMutex_.
  /// launch(): drops what the problem holds of earlier solving
  /// (Problem::removeAllSolutions), the problem as it stood kept in
  /// `before` where that is still empty, for the run's save copy.
  void dropEarlierSolve(std::unique_ptr<Problem>& before);
  /// launch() and launchStacking(), once nothing can refuse the run: what
  /// the run's save copy is until the run has a better one (SaveStart).
  /// `before`: what dropEarlierSolve kept, if it dropped anything.
  void keepSaveStart(std::unique_ptr<Problem> before);
  /// The run removes a saved solution: one of the save copy's (there as
  /// the run began, SaveStart::mark) is kept for it.
  void dropSolution(unsigned int index);
  /// The run throws its results away (an abort, a failure): the problem's
  /// solutions and the save copy of the run's start with them.
  void dropRunResults();
  /// Of saveCopy(): the Move copy's problem but for its solutions, as it
  /// stands; with the lock held.
  [[nodiscard]] Problem slideCopyNow() const;

  // what is found
  /// `waited`: one of the starts searchWaiting goes through, which a save
  /// copy holds as under search until this has written what became of it.
  bool onAssembly(Assembly assembly, bool waited = false);
  bool onSlidingAssembly(Assembly assembly);
  /// The assembly callback of a sliding run that searches: a start layout
  /// is kept aside (SlideRun::found) and the assembly search stopped there
  /// by the answer false, which stops that assemble() call alone and asks
  /// no token (decision 0009); the next call carries on past the start.
  bool onSlideStart(Assembly assembly);
  /// The assembly search of a sliding run that searches, from where it
  /// stands to its end or a stop: each start it finds stops it
  /// (onSlideStart) and is searched with it stopped (searchWaiting), then
  /// it goes on to the next. It runs as the plain search on one thread,
  /// whose stopped position is small and exact (a split or vector search
  /// stopped at every start would leave a position that grows with the
  /// starts found), so the starts come in one order whatever the thread
  /// count. `token` stops it, the assembly's (a save point stops it between
  /// two starts); but the search of a board with one start at the most
  /// (oneAssemblyAtMost_) goes on to its end right after the hand-over,
  /// whatever save point is asked for, so the position beside that start is
  /// a finished search's, as the vector search left it. What its last
  /// assemble() answered.
  RunEnd searchStarts(const SolveOptions& o, const SearchOptions& search, const StopToken& token);
  /// What waits for the run with the assembly search stopped: the
  /// assemblies a paused run had not finished with (those it had counted go
  /// straight to be taken apart, the others as if just found) and, of a
  /// sliding run that searches, the starts its assembly search just found
  /// (SlideRun::found); those the run does not come to go back to the
  /// problem's list. Such a sliding run takes the assembler's position
  /// here, for a save copy (SlideRun::idle).
  void searchWaiting(const SolveOptions& o);
  /// Under resultsMutex_: a sliding start is counted, with what its search
  /// came to written in the same hold.
  void countSlideStart();
  [[nodiscard]] std::string slidingSummary(const SolveOptions& o) const;
  void enqueue(TakeApartTask task);
  void takenApart(TakeApartTask& task, TakeApartResult& r);
  void addSolution(TakeApartTask& task, Separation separation);
  void trimSavedSolutions(bool bySolutions = false);
  void applyLiveSort();

  // the take-apart workers
  TakeApartPool* startWorkers(const Plan& plan, unsigned int workers, unsigned int beside,
                              unsigned int budget, unsigned int searchCores);
  void stopWorkers();
  void requestStop(const StopSource& source, StopKind kind);

  void beginPhase(Phase phase);
  void endPhase(std::atomic<std::uint64_t>& total);
  void publishAssembler(Assembler* assembler);
  [[nodiscard]] std::uint64_t runMs() const;
  [[nodiscard]] std::uint64_t phaseMs() const;
  [[nodiscard]] float averageDisassemblySeconds() const;

  Puzzle& puzzle_;
  Problem& problem_;
  SolveOptions options_;
  /// A sliding puzzle: runs search each start to the goal.
  bool sliding_ = false;
  /// A stacking puzzle: runs search the start stacking to the goal.
  bool stacking_ = false;

  /// The owner's calls one at a time; the run's thread.
  std::mutex controlMutex_;
  std::thread runner_;

  SolveStateCell state_;
  std::atomic<Phase> phase_{Phase::None};
  std::atomic<std::int64_t> phaseOriginNs_{0};
  std::atomic<std::int64_t> runOriginNs_{0};

  /// Guards what other threads read of the run: its stop sources, the
  /// assembler while it is being made or replaced, the disassemblers.
  mutable std::mutex runMutex_;
  StopSource runStop_;
  /// A child of runStop_: the assembly search alone (save points).
  StopSource assemblyStop_;
  /// The run's drop of the move a pause would keep (dropMove): its own
  /// source, apart from runStop_, as no stop kind says "keep nothing";
  /// made with runStop_, never reset.
  StopSource runDrop_;
  Assembler* published_ = nullptr;
  /// How far the assembler was when it was withdrawn.
  std::atomic<float> lastFinished_{0};
  /// The threads the take-aparts spread their levels over, and the
  /// take-aparts' workers, queue and disassemblers (TakeApartPool: the one
  /// the CLI has); kept after a run for its statistics, replaced by the
  /// next. The pointers under runMutex_; the run's thread uses its own
  /// run's pool without it.
  std::unique_ptr<ThreadPool> takeApartThreads_;
  std::unique_ptr<TakeApartPool> takeAparts_;
  /// takeAparts_ is the run under way's (startWorkers), not the last run's
  /// kept for its statistics. Under runMutex_.
  bool takeApartsOfRun_ = false;
  /// The take-aparts finished in the solve's runs before the one under way,
  /// and their time in all, in nanoseconds: added to the run's own for the
  /// mean the save point's estimate goes by (savePointEstimateLocked), so
  /// that a run carried on after a pause or a save point knows it at once.
  /// Added to as the next run's take-aparts begin (startWorkers); forgotten
  /// when Solve or Prepare starts the solve anew, as the slide search's
  /// splits are (SlideRun::move). Under runMutex_.
  std::uint64_t earlierTakeAparts_ = 0;
  std::uint64_t earlierTakeApartNs_ = 0;
  /// takeAparts_ is of the solve under way, its times not yet added to
  /// those; false once Solve or Prepare starts the solve anew. Under
  /// runMutex_.
  bool takeApartsOfSolve_ = false;

  /// The search: made by a run, kept across pauses (a paused run carries
  /// on with it), dropped when the solve starts again or is aborted.
  /// Written by the run's thread (or the owner while nothing runs).
  std::unique_ptr<Assembler> assembler_;
  /// The matrix of that search holds one assembly at the most: every part
  /// has as many placements as pieces (a board whose pieces all have their
  /// starts). Read off the matrix as it is built, before a position is
  /// restored; the run's thread's, with assembler_.
  bool oneAssemblyAtMost_ = false;

  /// Guards the problem while a run is active.
  mutable std::mutex resultsMutex_;
  /// Thins kept solutions as they grow (the solve thread's
  /// dropMultiplicator); under resultsMutex_.
  unsigned int dropMultiplicator_ = 1;
  /// The current run's time is in the problem's time used; under resultsMutex_.
  bool runTimeAdded_ = false;
  /// What a save writes of the problem while the run goes on and has
  /// nothing newer to give (saveCopy): the problem as the run's launch
  /// found it (solve_session_internal.h). Made by launch() once nothing can
  /// refuse the run, before the state says it is active; let go as the
  /// run's thread ends (after the state says it is over) and where the run
  /// throws its results away.
  struct SaveStart;
  std::unique_ptr<SaveStart> saveStart_;
  /// Moves whenever saveStart_ is made or let go: a copy taken in parts
  /// (saveCopy) begins again when it has moved between two of them.
  std::uint64_t saveSerial_ = 0;
  /// About the bytes of saved solutions saveCopy() copies in one hold of
  /// the lock (one solution at the least). The tests set it small.
  std::atomic<std::size_t> saveChunkBytes_{std::size_t{4} << 20};
  /// What searchWaiting goes through (the problem's pending list as the
  /// run began, or the starts the assembly search of a sliding run just
  /// found) and how many of them it has taken up; those from waitingAt_ on
  /// still wait.
  std::vector<PendingAssembly> waiting_;
  std::size_t waitingAt_ = 0;
  /// What the current run does with an assembly; set before it searches.
  Action action_ = Action::CountAssemblies;
  SolveOptions runOptions_;
  /// The current stacking run runs on the Panex search
  /// (panex::runsOnPanexSearch); under runMutex_.
  bool runOnPanex_ = false;

  /// The lines for the log (takeLog), written by the search threads.
  mutable std::mutex logMutex_;
  std::vector<LogLine> log_;
  void addLog(LogLevel level, std::string text);
  /// For the tests (SolveSessionTestAccess): told each line as it is
  /// logged, on the thread that logs it, outside logMutex_; set only while
  /// no run is active. Empty for none.
  std::function<void(LogLevel, const std::string&)> logHook_;
  /// For the tests (SolveSessionTestAccess): told each slide search of a
  /// run as it is set up, right before it begins, on the run's thread: they
  /// set what the options do not reach and wrap its callbacks to land a
  /// request at a point of a move (never its workDir, which the session
  /// has read by then); set only while no run is active. Empty for none.
  std::function<void(sliding::SlideSearch&)> searchHook_;
  /// For the tests (SolveSessionTestAccess): told the Panex search of a
  /// stacking run as it is set up, right before it begins, on the run's
  /// thread: they set its level callback to hold the run at a level (never
  /// its workDir, which the session has read by then); set only while no
  /// run is active. Empty for none.
  std::function<void(panex::PanexSearch&)> panexHook_;
  /// For the tests (SolveSessionTestAccess): told as the assembly search of
  /// a sliding run that searches has stopped at a start it found, before
  /// the run takes that start in (searchStarts), on the run's thread: a save
  /// copy taken here is the solve at the position before the start; set
  /// only while no run is active. Empty for none.
  std::function<void()> foundHook_;
  mutable std::mutex failureMutex_;
  std::optional<SolveFailure> failure_;

  /// The arrangements the solve's slide searches have visited (its runs
  /// before this one included: a run starts it at the problem's count,
  /// and its end puts it back there) and how deep the search under way is
  /// (the solve thread's slide members). A stacking run's search reports
  /// here too: the stackings it has found (slideProgress_), how deep both
  /// ends are (searchDepth_), and the moves traced back once they met.
  std::atomic<std::uint64_t> slideProgress_{0};
  std::atomic<std::uint64_t> searchDepth_{0};
  std::atomic<std::uint64_t> searchTraced_{0};

  /// What the slide searches of a sliding run keep, and what they came to
  /// (the solve thread's slide members; the counts under resultsMutex_).
  /// Only the sliding flow uses them (solve_session_sliding.cpp).
  struct SlideRun {
    /// The pool the search spreads its levels over (made per run, with the
    /// solve's thread budget).
    std::unique_ptr<ThreadPool> pool;
    /// Since when a slide search of the run has been taking up its saved
    /// search (SlideSearch::pickingUpSince); 0 while none does.
    std::atomic<std::int64_t> pickingUpSince{0};
    /// The part of a move the run's slide search is in while it visits no
    /// arrangement (SlideSearch::phase).
    sliding::SlidePhaseProgress phase;
    /// The half of its path the run's slide search makes once its two ends
    /// met (SlideSearch::halves).
    sliding::SlideHalfProgress halves;
    /// The levels the switch of a search carried on as the relaxed puzzle's
    /// writes again, and that search's cuts (SlideSearch::carry). Cleared
    /// as a run begins.
    sliding::SlideCarryProgress carry;
    /// The level the run's slide search makes in parts because the disk is
    /// short (SlideSearch::partsTell).
    sliding::SlidePartsProgress parts;
    /// The move the run's slide search has under way, and each end's last
    /// whole level's split of its time (SlideSearch::moveTell): what
    /// SolveProgress::slideMove is worked out from. The splits outlive the
    /// run: kept while the same search is carried on from the depth it
    /// stood at (a run after a pause or a save point), forgotten when the
    /// solve starts anew; never saved.
    sliding::SlideMoveTell move;
    /// The edge count of the run's slide search with a window of 4 levels
    /// or more (SlideSearch::windowEdgeTell). Cleared as a run begins.
    sliding::SlideWindowEdgeProgress edge;
    /// The folders the run's slide searches told they use
    /// (SlideSearch::folderUse; foldersInUse()). Cleared as a run begins.
    sliding::SlideFolderUse folders;
    /// Of the run's searches with such a window: the most one-way repeats
    /// any found at its edge over the whole search, and its window, for the
    /// note at the run's end (0: none above 0). Cleared as a run begins.
    std::uint64_t edgeRepeats = 0;
    unsigned int edgeWindow = 0;
    /// Of a run in Efficiency mode carried on after a pause: each start
    /// pending as it began whose search is carried on from a saved search
    /// that keeps every level (sliding::carrySource: the switch from it, or
    /// a later run of the search the switch made), with those folders; empty
    /// for any other run. Written by launch() before the run's thread starts.
    std::vector<std::pair<Assembly, sliding::SlideCarrySource>> carrySources;
    /// Of those, the ones whose search is under way, or was stopped by the
    /// run's stop (and, as the run begins, its first start's: an abort
    /// before any search began): an abort of the run cancels that search and
    /// keeps the saved search it carries on from (endRun, abort()). Under
    /// resultsMutex_ while the run is active.
    std::vector<sliding::SlideCarrySource> keptFull;
    /// The run ended on an abort that kept `keptFull` (endRun): paused, its
    /// start pending, for abort() to tidy up after.
    std::atomic<bool> abortKept{false};
    /// The slide searches under way, and what one does once the run is
    /// stopped (what it writes as it saves itself).
    std::atomic<unsigned int> searching{0};
    sliding::SlideStopProgress stop;
    unsigned int startsCut = 0;
    /// The starts whose search, keeping a window of levels and asked for
    /// the meeting alone, ended where its two ends met (SlideOutcome::Met):
    /// they slide to the goal, in metMoves at the fewest, and no path was
    /// made of them. relaxedMet: those are the relaxed puzzle's moves
    /// (SlideMeeting::relaxed), which the board's are no fewer than;
    /// carriedMet: the move the search that met at metMoves was carried on
    /// from as the relaxed puzzle's (SlideMeeting::carriedFrom, both cuts
    /// together), its moves then not the relaxed puzzle's fewest, 0 for
    /// none.
    unsigned int startsMet = 0;
    unsigned int metMoves = 0;
    bool relaxedMet = false;
    unsigned int carriedMet = 0;
    /// The solutions kept that are the relaxed puzzle's paths replayed on
    /// the board (slideRelaxedPaths).
    SlideRelaxedPaths relaxed;
    bool memoryCut = false;
    /// The grid this run's slide searches hold their stops to (optimized
    /// paths, sliding::searchGrid); 0 for every stop. Set as the run begins.
    int grid = 0;
    /// The timing of the slide search's moves (the problem keeps their
    /// times, Problem::getSlideLevelMs): when the move under way began, and
    /// whether a search is timing one. Under resultsMutex_.
    std::chrono::steady_clock::time_point levelStart;
    bool levelTiming = false;
    std::uint64_t memoryStates = 0;
    std::string diskError;
    bool diskHeldToFree = false;
    /// A search that filled its disk budget was saved to be carried on.
    bool diskSaved = false;
    /// The search did not run: its start's saved search could not be read
    /// back and is kept as it is (SlideSearch::savedUnread). Atomic for
    /// slideSavedUnread().
    std::atomic<bool> savedUnread{false};
    /// The search was refused before it searched anything: asked to carry a
    /// saved search that keeps every level on with a window of levels
    /// (Efficiency mode's Continue, windowFromSaved), it could not
    /// (SlideSearch::fromSavedRefused; diskError says why). The saved
    /// search is kept as it was. Or, carried on as the relaxed puzzle's, the
    /// first level made at an end found an arrangement in its guard level
    /// (SlideSettings::wallExtra): that level was searched and dropped, and
    /// guardWhy says what was found, in the app's words (diskError has the
    /// command line's); empty for any other refusal.
    bool fromSavedRefused = false;
    std::string guardWhy;
    /// The search the run carried on from was cut for the switch (Free Disk
    /// and Continue, SlideSettings::freeDisk; SlideSearch::cutFrom): by this
    /// run or an earlier one. A refusal then cannot go back to it as it was.
    bool cut = false;
    /// The run carries saved searches on (Continue). A solve begun anew has
    /// thrown the problem's saved searches away, and throws away what is
    /// left in a start's folder too: one whose state could not be read is
    /// in nobody's list (discardSaved), and would stop every solve of its
    /// start.
    bool resume = true;
    /// That search's start went back as pending and the run pauses: no more
    /// starts this run (written as the start's search ends, on the run's
    /// thread, which reads it; the tests' seam hands starts over without a
    /// run).
    bool diskHalted = false;
    /// A start's search stopped at a save point (SlideSearch::savePoint) and
    /// its start went back as pending: no more starts this run, and no note
    /// (the run's thread's, as diskHalted).
    bool savePointCut = false;
    /// A start's search that stopped is not saved as it stopped
    /// (SlideSearch::savedAsStopped off: not saved at all, its start
    /// searched again from the first move, or left as an earlier save has
    /// it), so a run that stopped at a level's end as wished did not pause
    /// with nothing to search again (the run's thread's, as diskHalted).
    bool stopUnsaved = false;
    /// The pause at the end of the level under way (pauseAtLevelEnd), one
    /// per run. None as a run begins (resetRun, under runMutex_, before the
    /// state says the run is active) and as it ends (leave, right before
    /// the state says so; no lock there, which leave's callers may hold
    /// others across). pauseAtLevelEnd changes it under runMutex_ with the
    /// state read under the same lock (None to Asked and back), so a call
    /// that came with the last run is refused or cleared by the next run's
    /// start, and none leaves a wish for a later run. Asked to Taken is the
    /// search thread's as a level ends (onSlideLevelEnd), where it asks for
    /// the save point, and the run's own thread's where the run stops at a
    /// save point somebody else asked for with the wish still kept
    /// (takeLevelEndAtSavePoint): from then on the run is pausing, and
    /// nothing takes that back.
    enum class LevelEnd : std::uint8_t { None, Asked, Taken };
    std::atomic<LevelEnd> levelEnd{LevelEnd::None};
    /// A slide search of the run is making levels with a save point at each
    /// one's end (canWaitAtLevelEnd): from the level search's first word of
    /// its depth, with a work folder, until the search of its start ends.
    std::atomic<bool> levelEnds{false};
    /// A save copy is the solve as it stands (SaveCopy::Kind::Move): from
    /// the first time a run that searches takes starts in (searchWaiting:
    /// those an earlier run left waiting, or the first its assembly search
    /// finds) until the run ends. `idleAt` is the assembler's position as
    /// it stood, stopped, when the starts were last taken in, which the
    /// problem no longer holds. It stays the solve's position while the
    /// assembly search goes on to its next start: every start handed over
    /// before it is counted or among the copy's waiting ones, and one handed
    /// over since is in none of them but in `found`, which a copy leaves
    /// out (carried on from `idleAt`, the search finds it again), until
    /// searchWaiting has taken the position after it and, in the same hold
    /// of the lock, the start. `current` is the start under search, off
    /// every list until what its search came to is written (in the same
    /// hold of the lock); `moved` the depth that search told last
    /// (SlideSearch::onDepth), none before its first; `searched` the solve's
    /// arrangements visited as of that level's end, or of the last search's
    /// (slideProgress_ runs ahead of it by the level under way). All under
    /// resultsMutex_.
    bool idle = false;
    SavedPosition idleAt;
    std::vector<Assembly> found;
    std::optional<Assembly> current;
    std::optional<std::uint64_t> moved;
    std::uint64_t searched = 0;
    /// A save was asked of the search under way for the end of its level
    /// (saveSoon, SlideSearch::saveSoon); cleared as a run begins.
    std::atomic<bool> saveSoon{false};
  };
  SlideRun slide_;
  /// The slide search is `depth` moves deep (SlideSearch::onDepth): the
  /// move just finished is timed, or the times are made to fit a search
  /// that begins or is carried on.
  void onSlideDepth(std::uint64_t depth);
  /// The last run paused at a save point and for no other reason
  /// (SolveProgress::atSavePoint: not with a pause wished for the end of a
  /// level, taken or kept, which makes the run the user's); written as the
  /// run ends.
  std::atomic<bool> atSavePoint_{false};
  /// The last run paused at the end of the level, as pauseAtLevelEnd asked,
  /// and for no other reason, its search saved there
  /// (SolveProgress::pausedAtLevelEnd; then atSavePoint_ is off); written
  /// as the run ends.
  std::atomic<bool> pausedAtLevelEnd_{false};
  /// Why the run's pause was asked for (pause): Shutdown once any call of
  /// the run said so; Asked as a run begins. And when its first pause was
  /// asked for, in the steady clock's nanoseconds (0: none yet): a move cut
  /// short is told with the time it had run until then, not until its
  /// search had saved itself.
  std::atomic<PauseReason> pauseWhy_{PauseReason::Asked};
  std::atomic<std::int64_t> pauseAskedNs_{0};
  /// note(), under failureMutex_.
  std::string note_;
  /// folderFailure(), under failureMutex_.
  std::optional<FolderFailure> folderFailure_;
  /// slideDiskStop(), under failureMutex_.
  std::optional<sliding::SlideDiskStop> slideDiskStop_;
  /// The saved search that kept every level which a slide search of this
  /// solve deleted once it no longer needed it (onSlideFreed), for the
  /// progress: kept from the run that did it until the solve is begun
  /// afresh or aborted. And what the run under way (or the last) says of
  /// it in its note: deleted, or kept and why; empty for a run that had
  /// none to delete. Both under failureMutex_.
  std::optional<sliding::SlideFreed> slideFreed_;
  std::string slideFreedNote_;
  /// What the run under way (or the last) says of Free Disk and Continue
  /// (SlideSettings::freeDisk): what its cut deleted, and a relaxed switch
  /// carried on as the board's own window (SlideSearch::boardWindowWhy);
  /// empty for a run that did neither. Under failureMutex_.
  std::string slideCutNote_;
  /// The run under way works in the problem's search folders (lockSearches
  /// said Ours: its lock taken, or none to be had where the folder's file
  /// system has no locks, so that such a run still names what it writes):
  /// written by launch() before the run's thread starts; foldersInUse()
  /// reads it with the state.
  std::atomic<bool> searchesOurs_{false};
  /// The lock of the problem's search folders while a run is under way
  /// (lockSearches): taken by launch() under controlMutex_ with no run
  /// active, let go by the run's thread as it ends (leave()).
  FileLock searchLock_;
  /// A search of this run stopped at its memory limit while other searches
  /// shared the memory (written by the run's thread, read by it for the
  /// notes).
  bool memoryShared_ = false;

  /// Where requestSample() and the searches' pictures meet.
  SearchSample sample_;

  std::atomic<int> liveSort_{-1};
  /// The furthest overall progress shown in this run.
  mutable std::atomic<float> progressShown_{0};

  // counts and times of the run (disasmPending and the others of the
  // original)
  std::atomic<unsigned int> assemblerThreads_{0};  ///< 0 until the assembler starts
  std::atomic<unsigned int> workerCount_{0};
  std::atomic<unsigned int> pending_{0};
  std::atomic<unsigned int> peakPending_{0};
  std::atomic<unsigned int> completed_{0};
  std::atomic<std::uint64_t> disasmMsTotal_{0};
  std::atomic<std::uint64_t> inseparable_{0};
  std::atomic<std::uint64_t> prepareMs_{0};
  std::atomic<std::uint64_t> reduceMs_{0};
  std::atomic<std::uint64_t> assemblyMs_{0};
  std::atomic<std::uint64_t> drainMs_{0};
};

}  // namespace sl
