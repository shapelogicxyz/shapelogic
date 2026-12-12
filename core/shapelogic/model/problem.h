// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// A problem: which shapes of the puzzle are the pieces (and how many of
/// each), which one is the result, the color rules, the piece groups, and
/// what solving found.
/// Ported from src/lib/problem.{h,cpp} (XML reading and writing lives in
/// shapelogic/io; the solver hooks such as setAssembler come with stages 3 and 5).
/// A stacking problem's board and its start and goal stacks are here too
/// (the rules that read them are shapelogic/model/stacking.h), and a sliding
/// problem's starts and goals on its board (shapelogic/model/sliding.h).

#include "shapelogic/base/assert.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/model/tilt_result.h"
#include "shapelogic/model/xml_element.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sl {

/// A move of a slide search whose time is not known (Problem::getSlideLevelMs):
/// one searched before the times were kept, such as by an older version.
inline constexpr std::uint64_t kUntimedMs = ~std::uint64_t{0};

/// The time a pause cut short of a slide search's move (Problem::getSlideCut):
/// the move that was under way (`move`, 1 for the first; 0 for none) and
/// how long it had run in the runs it was cut in (`ms`). Continue goes on
/// with the move, and its time once it is made adds this, so that the
/// moves' times hold the whole of it, the work that was dropped too. Of
/// that, `keptMs` is the time held in the work a pause kept of the move
/// (partial.bin), which a run that goes on from it adds to; a pause that
/// keeps nothing makes it 0, and `ms` stays. Read only beside a sidecar of
/// that move, or by a run that took its work up: a drop of that work
/// (sliding.dropHalfBuilt) leaves it, and neither is there after.
struct SlideCutTime {
  std::uint64_t move = 0;
  std::uint64_t ms = 0;
  std::uint64_t keptMs = 0;
  friend bool operator==(const SlideCutTime&, const SlideCutTime&) = default;
};

class Puzzle;
class Voxel;

/// How far solving a problem has got. The numbers are the file's `state`
/// attribute (solveState_e in the original).
enum class ProblemState : std::uint8_t {
  Unsolved = 0,  ///< nothing done yet
  Solving = 1,   ///< started, not finished; a saved search position may exist
  Solved = 2,    ///< finished; the counts are complete
  Unknown = 3,   ///< edited after solving: the counts are gone, solutions may remain
};

/// A game played by hand on a problem (the front end's Play tab, decision
/// 0039): the moves file's text, which only the front end reads, its count
/// of moves (those taken back with Undo among them) and the move the board
/// shows. The counts are -1 when not known (a file of v2.3 kept the text
/// alone); an empty text is no game.
struct PlayGame {
  std::string text;
  std::int64_t moves = -1;
  std::int64_t at = -1;
  bool operator==(const PlayGame&) const = default;
};

/// "No shape": the value of an unset result or goal shape.
inline constexpr unsigned int kNoShape = 0xFFFFFFFF;

/// "No limit": the value of an unset maximum number of holes.
inline constexpr unsigned int kNoMaxHoles = 0xFFFFFFFF;

/// Piece groups of a part: `count` of its pieces belong to group `group`.
struct PartGroup {
  unsigned short group = 0;
  unsigned short count = 0;
  bool operator==(const PartGroup&) const = default;
};

/// A shape used as pieces of a problem, with the number of pieces.
struct Part {
  unsigned short shapeId = 0;
  unsigned short min = 0;
  unsigned short max = 0;
  std::vector<PartGroup> groups;
  bool operator==(const Part&) const = default;
};

/// The most pieces a part holds: its minimum, maximum and group counts
/// are this wide (a part's piece numbers, and the saved files' counts).
inline constexpr unsigned int kMaxPartCount = std::numeric_limits<unsigned short>::max();
static_assert(kMaxPartCount == std::numeric_limits<decltype(Part::max)>::max() &&
                  kMaxPartCount == std::numeric_limits<decltype(Part::min)>::max() &&
                  kMaxPartCount == std::numeric_limits<decltype(PartGroup::count)>::max(),
              "a part's counts are kMaxPartCount wide");
/// The highest group number of a part's pieces.
inline constexpr unsigned int kMaxPartGroup = std::numeric_limits<decltype(PartGroup::group)>::max();

/// Why a part cannot take one more piece: it holds kMaxPartCount.
inline constexpr const char* kPartFullText = "a part holds at most 65535 pieces";
static_assert(kMaxPartCount == 65535, "kPartFullText names the number");

/// An assembly a paused solve had found but not finished with (still to be
/// taken apart). The next run does it first.
struct PendingAssembly {
  Assembly assembly;
  bool counted = false;  ///< already counted in the assemblies, with these numbers
  std::uint64_t assemblyNumber = 0;
  std::uint64_t solutionNumber = 0;
  bool operator==(const PendingAssembly&) const = default;
};

/// A less-than of saved solutions.
using SolutionLess = bool (*)(const Solution&, const Solution&);

/// The order Problem::sortSolutions(by) sorts in (0 by assembly number, 1
/// by level, 2 by moves, 3 by the pieces used); null for another number.
/// For a front end that shows the solutions sorted without sorting them.
[[nodiscard]] SolutionLess solutionSortOrder(int by);

/// A new problem uid (Problem::getUid): 64 random bits, never 0.
[[nodiscard]] std::uint64_t newProblemUid();

/// One problem of a puzzle. A value inside its Puzzle; operations that look
/// at shapes or colors take that puzzle as a parameter.
///
/// A problem has parts (shapes with a piece count range); the pieces are
/// numbered part by part, each part taking `max` numbers. Assemblies and
/// solutions list their placements in that order.
class Problem {
 public:
  Problem() = default;

  /// A copy of the definition only: no name, no solutions, unsolved
  /// (problem_c's copy constructor), and a uid of its own.
  [[nodiscard]] Problem copyDefinition() const;

  /// What names this problem for good (decision 0044): kept through
  /// renames, moves, undo and saves, and part of the name of its saved
  /// searches, so that two problems alike in every cell still have their
  /// own. 0 only for a problem that a version before uids left paused
  /// (its saved search is named without one); a default-made problem has
  /// 0 too, until a puzzle adds it (Puzzle::addProblem gives it one).
  [[nodiscard]] std::uint64_t getUid() const { return uid_; }
  /// Gives the problem a new uid: its saved searches are no longer its own.
  void renewUid();
  /// Sets the uid: a merge's, where another copy's problem takes the place
  /// of one of this puzzle's and keeps that one's name for good.
  void setUid(std::uint64_t uid) { uid_ = uid; }

  /// The digests of the problem's definition at its earlier saves, newest
  /// first (at most io::kMaxHistory): each a state it was saved in before
  /// it changed (Document::save), as a shape keeps them
  /// (Voxel::getHistory). Not copied by copyDefinition: a copy is a
  /// problem of its own.
  [[nodiscard]] const std::vector<std::uint64_t>& getHistory() const { return history_; }
  void setHistory(std::vector<std::uint64_t> history) { history_ = std::move(history); }

  [[nodiscard]] const std::string& getName() const { return name_; }
  void setName(const std::string& nm) { name_ = nm; }

  // ---- result and goal shapes ---------------------------------------------

  /// Sets the result shape; a different shape drops all solutions and the
  /// sliding starts and goals (they are cells of the result).
  void setResultId(const Puzzle& puzzle, unsigned int shape);
  /// Unsets the result shape and drops all solutions and the sliding
  /// starts and goals.
  void clearResult();
  [[nodiscard]] bool resultValid() const { return result_ != kNoShape; }
  [[nodiscard]] unsigned int getResultId() const {
    SL_ASSERT(resultValid());
    return result_;
  }
  /// The result shape's voxel space.
  [[nodiscard]] const Voxel& resultShape(const Puzzle& puzzle) const;

  /// The goal map of sliding puzzles (optional; not used by the assembler).
  void setGoalId(const Puzzle& puzzle, unsigned int shape);
  void clearGoal();
  [[nodiscard]] bool goalValid() const { return goal_ != kNoShape; }
  [[nodiscard]] unsigned int getGoalId() const {
    SL_ASSERT(goalValid());
    return goal_;
  }

  // ---- stacking ---------------------------------------------------------------

  /// The rod set (board) of a stacking problem, the puzzle's rod set
  /// number; stacking::kNoRodSet when it has none.
  [[nodiscard]] unsigned int getRodSetId() const { return rodSetId_; }
  void setRodSetId(unsigned int id) { rodSetId_ = id; }
  void clearRodSet() { rodSetId_ = stacking::kNoRodSet; }
  /// True when the problem's rod set is one of the puzzle's.
  [[nodiscard]] bool rodSetValid(const Puzzle& puzzle) const;
  /// The discs on each rod at the start and at the goal. A shape removed,
  /// two shapes swapped or a piece count lowered (setShapeMaximum) keeps
  /// them in step: a disc that is no longer a piece goes off its rod.
  [[nodiscard]] const stacking::StackMap& startStacks() const { return startMap_; }
  [[nodiscard]] const stacking::StackMap& goalStacks() const { return goalMap_; }
  [[nodiscard]] stacking::StackMap& editStart() { return startMap_; }
  [[nodiscard]] stacking::StackMap& editGoal() { return goalMap_; }

  // ---- sliding -----------------------------------------------------------------

  /// The starts and goals of a sliding problem, on the cells of its result
  /// (a start/goal shape). They go when the result changes or is removed;
  /// sliding::noteShapeRemoved and noteShapeSwap keep the pieces they name
  /// in step with the puzzle's shapes.
  [[nodiscard]] const SlideMarks& slideMarks() const { return slideMarks_; }
  [[nodiscard]] SlideMarks& editSlideMarks() { return slideMarks_; }

  // ---- parts and pieces -----------------------------------------------------

  /// The puzzle removed shape `shapeId`: drops its part and its uses, and
  /// renumbers the shapes above it; a removed result takes the solutions
  /// along, as clearResult does. Called by Puzzle::removeShape.
  void removeShape(unsigned int shapeId);
  /// The puzzle swapped two shapes. Called by Puzzle::exchangeShapes.
  void exchangeShapes(unsigned int shapeId1, unsigned int shapeId2);

  /// Drops the parts, result and goal that name shapes at or above
  /// `numShapes` (a problem copied from another puzzle).
  void dropShapesFrom(unsigned int numShapes);

  // A problem taken into another puzzle (a merge of two files, app/merge.h)
  // names that puzzle's parts: each number of it that names a shape, a
  // color or a rod set goes through a map from its own puzzle's places to
  // the other's (entry i is the new place of part i; 0xFFFFFFFF, kNoShape,
  // for a part the other puzzle lacks). Each answers false, with nothing
  // changed, when the problem names a part without an entry. The saved
  // solutions stay as they are: they list their pieces by the parts'
  // order, which no map changes.

  /// The shapes: the parts', the result, the goal, the discs of the stacks
  /// and the pieces of the slide marks (a marked piece cannot go past place
  /// SlideMarks::kMaxMark - 1). Two shapes may not get one place.
  [[nodiscard]] bool remapShapes(std::span<const unsigned int> map);
  /// The colors of the color rules, both sides of each (place 0 is color
  /// number 1). A rule that names a color past the map (one its own puzzle
  /// does not have: a file may hold such a rule, which allows nothing) is
  /// dropped.
  [[nodiscard]] bool remapColors(std::span<const unsigned int> map);
  /// The rod set; a problem without one stays so.
  [[nodiscard]] bool remapRodSet(std::span<const unsigned int> map);

  /// Sets the minimum number of pieces of a shape (adding the part if needed).
  void setShapeMinimum(const Puzzle& puzzle, unsigned int shapeId, unsigned int count);
  /// Sets the maximum number of pieces of a shape; 0 removes the part.
  void setShapeMaximum(const Puzzle& puzzle, unsigned int shapeId, unsigned int count);
  /// The minimum / maximum for a shape, 0 when it is not a part.
  [[nodiscard]] unsigned int getShapeMinimum(unsigned int shapeId) const;
  [[nodiscard]] unsigned int getShapeMaximum(unsigned int shapeId) const;
  /// True when the shape is a part, the result or the goal.
  [[nodiscard]] bool usesShape(unsigned int shapeId) const;

  [[nodiscard]] unsigned int getNumberOfParts() const {
    return static_cast<unsigned int>(parts_.size());
  }
  [[nodiscard]] const std::vector<Part>& getParts() const { return parts_; }
  [[nodiscard]] unsigned int getPartMinimum(unsigned int partId) const {
    SL_ASSERT(partId < parts_.size());
    return parts_[partId].min;
  }
  [[nodiscard]] unsigned int getPartMaximum(unsigned int partId) const {
    SL_ASSERT(partId < parts_.size());
    return parts_[partId].max;
  }
  [[nodiscard]] unsigned int getShapeIdOfPart(unsigned int partId) const {
    SL_ASSERT(partId < parts_.size());
    return parts_[partId].shapeId;
  }
  /// The part of a shape; the shape must be a part.
  [[nodiscard]] unsigned int getPartIdForShape(unsigned int shapeId) const;
  /// The voxel space of a part.
  [[nodiscard]] const Voxel& partShape(const Puzzle& puzzle, unsigned int partId) const;
  /// Swaps two neighboring parts, renumbering the pieces of all solutions.
  void exchangeParts(unsigned int partId1, unsigned int partId2);

  /// The number of pieces: the sum of the parts' maxima.
  [[nodiscard]] unsigned int getNumberOfPieces() const;
  /// The part of a piece.
  [[nodiscard]] unsigned int getPartIdToPieceId(unsigned int pieceId) const;
  /// Which piece of its part a piece is (0 for the first).
  [[nodiscard]] unsigned int getPartIndexToPieceId(unsigned int pieceId) const;

  // ---- color rules ---------------------------------------------------------

  /// Color 0 is neutral. Unless `strict`, a neutral cell on either side
  /// goes anywhere; otherwise a piece color may go into a result color
  /// only when allowed. With `strict` a cell may only go into a result cell
  /// of the same color, neutral included. Without colors everything fits.
  [[nodiscard]] bool placementAllowed(const Puzzle& puzzle, unsigned int pc, unsigned int res,
                                      bool strict = false) const;
  /// Allows piece color `pc` in result color `res` (both 1-based).
  void allowPlacement(const Puzzle& puzzle, unsigned int pc, unsigned int res);
  void disallowPlacement(const Puzzle& puzzle, unsigned int pc, unsigned int res);
  /// The allowed pairs, (pc-1) << 16 | (res-1), as the file stores them.
  [[nodiscard]] const std::set<std::uint32_t>& getColorConstraints() const {
    return colorConstraints_;
  }
  // ---- groups ---------------------------------------------------------------

  /// Puts `count` pieces of a part into group `group`; count 0 removes it.
  /// The disassembler stops taking apart a clump of pieces of one group;
  /// group 0 means a piece of its own.
  void setPartGroup(unsigned int partId, unsigned short group, unsigned short count);
  [[nodiscard]] unsigned short getNumberOfPartGroups(unsigned int partId) const;
  [[nodiscard]] unsigned short getPartGroupId(unsigned int partId, unsigned int groupIdx) const;
  [[nodiscard]] unsigned short getPartGroupCount(unsigned int partId,
                                                 unsigned int groupIdx) const;

  // ---- maximum number of holes ------------------------------------------------

  [[nodiscard]] bool maxHolesDefined() const { return maxHoles_ != kNoMaxHoles; }
  [[nodiscard]] unsigned int getMaxHoles() const {
    SL_ASSERT(maxHolesDefined());
    return maxHoles_;
  }
  void setMaxHoles(unsigned int value) {
    SL_ASSERT(value < kNoMaxHoles);
    maxHoles_ = value;
  }
  void setMaxHolesInvalid() { maxHoles_ = kNoMaxHoles; }

  // ---- solving state and results ----------------------------------------------

  [[nodiscard]] ProblemState getSolveState() const { return state_; }
  [[nodiscard]] bool numAssembliesKnown() const { return state_ != ProblemState::Unsolved; }
  [[nodiscard]] bool numSolutionsKnown() const { return state_ != ProblemState::Unsolved; }
  [[nodiscard]] bool usedTimeKnown() const { return state_ != ProblemState::Unsolved; }
  [[nodiscard]] std::uint64_t getNumAssemblies() const {
    SL_ASSERT(numAssembliesKnown());
    return numAssemblies_;
  }
  [[nodiscard]] std::uint64_t getNumSolutions() const {
    SL_ASSERT(numSolutionsKnown());
    return numSolutions_;
  }
  /// Time spent solving, in whole seconds.
  [[nodiscard]] std::uint64_t getUsedTime() const {
    SL_ASSERT(usedTimeKnown());
    return usedMs_ / 1000;
  }
  /// Time spent solving, in milliseconds.
  [[nodiscard]] std::uint64_t getUsedMs() const {
    SL_ASSERT(usedTimeKnown());
    return usedMs_;
  }

  /// How much the solver went through: search steps (or arrangements), the
  /// depth of a sliding search, and the assemblies tried for taking apart.
  /// 0 when unknown.
  [[nodiscard]] std::uint64_t getSearched() const { return searched_; }
  [[nodiscard]] std::uint64_t getSearchDepth() const { return searchDepth_; }
  [[nodiscard]] std::uint64_t getTriedApart() const { return triedApart_; }
  void setSearchStats(std::uint64_t s, std::uint64_t depth, std::uint64_t apart) {
    searched_ = s;
    searchDepth_ = depth;
    triedApart_ = apart;
  }

  /// The grid a sliding solve held its stops to (optimized paths, the
  /// cells a side of SlideSearch::grid), so that its solutions are known to
  /// be found on it; 0 when every stop was searched. Kept in the file, and
  /// dropped with the counts.
  [[nodiscard]] unsigned int getSlideGrid() const { return slideGrid_; }
  void setSlideGrid(unsigned int size) { slideGrid_ = size; }

  /// How long each move deep of the slide search under way took, in
  /// milliseconds (entry k is move k + 1; kUntimedMs when not known): what
  /// the Performance Analysis forecasts from (shapelogic/solve/slide_forecast.h).
  /// Kept while the solve is open, so a paused one and its crash recovery
  /// copy have it; dropped when the solve is through and with the counts.
  [[nodiscard]] const std::vector<std::uint64_t>& getSlideLevelMs() const {
    return slideLevelMs_;
  }
  void setSlideLevelMs(std::vector<std::uint64_t> ms) { slideLevelMs_ = std::move(ms); }

  /// The time a pause cut short of the move after the last one timed
  /// (SlideCutTime; its `move` is getSlideLevelMs().size() + 1 where it
  /// counts), added to that move's time once it ends. Kept and dropped with
  /// the moves' times.
  [[nodiscard]] SlideCutTime getSlideCut() const { return slideCut_; }
  void setSlideCut(SlideCutTime cut) { slideCut_ = cut; }

  /// What the problem names changed under it (a shape of its own replaced
  /// by another: a merge's): what solving found no longer holds, as after
  /// an edit of its pieces. The counts, the saved position, the assemblies
  /// still to take apart and the other tilts' results go, and a problem
  /// that was solving or solved is Unknown; the saved solutions stay.
  void definitionChanged();

  /// Takes what a solve left in `from`, a problem with the same definition
  /// (the same one in another copy of the file), in place of its own: the
  /// state, the counts, the time, the search's numbers, the saved position,
  /// the assemblies still to take apart and the other tilts' results. The
  /// saved solutions are not touched.
  void takeResultsFrom(const Problem& from);

  /// Whether takeResultsFrom(other) would change nothing.
  [[nodiscard]] bool sameResultsAs(const Problem& other) const;

  /// Raises the counts to what the saved list holds, where they are known
  /// and lower: `assemblies` saved solutions, `solutions` of them with a
  /// take-apart (a list united from two files may hold more than the one
  /// solve counted). True when a count was raised.
  bool raiseCounts(std::uint64_t assemblies, std::uint64_t solutions);

  /// Marks the problem as being solved (without a saved position).
  void markSolving() { state_ = ProblemState::Solving; }
  /// Marks solving as finished.
  void finishedSolving() { state_ = ProblemState::Solved; }
  /// Moves to the Unknown state, dropping the counts and the saved position.
  void makeUnknown();

  void incNumAssemblies() {
    SL_ASSERT(state_ == ProblemState::Solving);
    numAssemblies_++;
  }
  void incNumSolutions() {
    SL_ASSERT(state_ == ProblemState::Solving);
    numSolutions_++;
  }
  void addTimeMs(std::uint64_t ms) {
    SL_ASSERT(state_ == ProblemState::Solving);
    usedMs_ += ms;
  }

  /// The search position of a paused solve, as the assembler wrote it, and
  /// the assembler version it belongs to. Empty when there is none.
  [[nodiscard]] const std::string& getAssemblerState() const { return assemblerState_; }
  [[nodiscard]] const std::string& getAssemblerVersion() const { return assemblerVersion_; }
  /// Stores a search position to be saved with the puzzle (written only
  /// while the problem is Solving and both strings are set); empty strings
  /// drop it.
  void setAssemblerState(std::string state, std::string version) {
    assemblerState_ = std::move(state);
    assemblerVersion_ = std::move(version);
  }
  /// Drops the position text once an assembler has taken it over (the
  /// version stays, as in the original).
  void clearAssemblerState() { assemblerState_.clear(); }

  /// Assemblies a paused solve still has to finish.
  [[nodiscard]] const std::vector<PendingAssembly>& getPending() const { return pending_; }
  void addPending(PendingAssembly p) { pending_.push_back(std::move(p)); }
  [[nodiscard]] std::vector<PendingAssembly> takePending();

  /// Drops all solutions and everything solving found, back to Unsolved;
  /// the other tilts' results go with them.
  void removeAllSolutions();

  // ---- the other tilts (decision 0056) --------------------------------------------

  /// A Tilted Square problem: what trying its pieces at the other tilts of
  /// the tray found, a result for each tilt begun, in kOtherTilts' order.
  /// They go wherever the solutions go (removeAllSolutions) and with any
  /// change of the pieces; with the saved solutions they are what an undo
  /// step of a settings change leaves out (copyWithoutSolutions).
  [[nodiscard]] const std::vector<TiltResult>& otherTilts() const { return otherTilts_; }
  /// The tilt's result, or null when it was not begun.
  [[nodiscard]] const TiltResult* otherTilt(TiltSlope slope) const;
  /// Sets a tilt's result, in place of the one it had.
  void setOtherTilt(TiltResult result);
  /// Drops one tilt's result (nothing when it has none), or all of them.
  void clearOtherTilt(TiltSlope slope);
  void clearOtherTilts() { otherTilts_.clear(); }

  // ---- saved solutions ----------------------------------------------------------

  [[nodiscard]] unsigned int getNumberOfSavedSolutions() const {
    return static_cast<unsigned int>(solutions_.size());
  }
  [[nodiscard]] const Solution& getSavedSolution(unsigned int sol) const {
    SL_ASSERT(sol < solutions_.size());
    return solutions_[sol];
  }
  [[nodiscard]] Solution& getSavedSolution(unsigned int sol) {
    SL_ASSERT(sol < solutions_.size());
    return solutions_[sol];
  }
  /// The newest id the problem gave: to a saved solution (Solution::getId()),
  /// or to a disassembly set afterwards (setSolutionDisassembly); 0 before
  /// the first. Ids only grow and are never reused within a problem, so a
  /// solution whose id is above an earlier lastSolutionId() was added since.
  [[nodiscard]] std::uint64_t lastSolutionId() const { return nextSolutionId_ - 1; }
  /// A counter that moves with every change of the saved list (a solution
  /// added, removed, moved by a sort, or the pieces of the solutions
  /// edited): two reads of the list with the same version saw the same
  /// list. Runtime only, like the ids.
  [[nodiscard]] std::uint64_t solutionsVersion() const { return solutionsVersion_; }
  /// This problem takes the place of `was`, an earlier or later state of
  /// itself (an undo or redo swapped them): its solution ids and its
  /// solutionsVersion() go on from the higher of the two, so that no id is
  /// given twice and no version names two lists, whichever way the history
  /// is walked (a solve undone and run again would give its new solutions
  /// the ids of the old ones).
  void countOnFrom(const Problem& was) {
    nextSolutionId_ = std::max(nextSolutionId_, was.nextSolutionId_);
    solutionsVersion_ = std::max(solutionsVersion_, was.solutionsVersion_) + 1;
  }

  // What a problem holds beside its definition and the state of its
  // solve: the saved solutions (with their ids, their version and what is
  // known of their order) and the assemblies still to take apart. They are
  // what a copy of a problem costs, and an undo step of a command that
  // changes neither keeps a copy without them (Document::
  // touchProblemSettings; cleanup item 17.10).

  /// A copy of the problem with no saved solution, no assembly to take
  /// apart and no other tilts' results. (Not const: they are moved aside
  /// while the rest is copied.)
  [[nodiscard]] Problem copyWithoutSolutions();
  /// Changes places with `other` in everything but the saved solutions, the
  /// assemblies to take apart and the other tilts' results, which each of
  /// the two keeps.
  void swapButSolutions(Problem& other);
  /// Takes copies of `from`'s saved solutions, assemblies to take apart
  /// and other tilts' results in place of its own.
  void copySolutionsFrom(const Problem& from);
  /// About the bytes the saved solutions, the assemblies to take apart and
  /// the other tilts' results hold, for the budget of the undo steps.
  [[nodiscard]] std::size_t solutionBytes() const;
  /// removeAllSolutions(), and the problem as it stood given back: a copy
  /// of everything else with the saved solutions, the assemblies to take
  /// apart and the other tilts' results moved into it, never copied. What
  /// a solve begun anew drops is kept whole so, for a save made while it
  /// runs (SolveSession::saveCopy).
  [[nodiscard]] Problem takeSolveOut();
  /// Puts `list` in place of the saved solutions: solutions of this
  /// problem's own, from another state of it (or copies of those), each
  /// with the id and the disassembly stamp it has. No id is given, and
  /// lastSolutionId() stays: the list of a save copy, put together again.
  void setSavedSolutions(std::vector<Solution> list);

  /// Adds an assembly as a solution, numbered as the current assembly count.
  void addSolution(Assembly assm);
  /// Adds an assembly as a solution with an explicit assembly number.
  void addSolution(Assembly assm, std::uint64_t assemblyNumber);
  /// Adds a solution with its disassembly, at `pos` (default: the end).
  void addSolution(Assembly assm, Separation disasm, std::uint64_t assemblyNumber,
                   std::uint64_t solutionNumber, unsigned int pos = 0xFFFFFFFF);
  void addSolution(Assembly assm, SeparationInfo disasm, std::uint64_t assemblyNumber,
                   std::uint64_t solutionNumber, unsigned int pos = 0xFFFFFFFF);
  /// The same, numbered with the current assembly and solution counts.
  void addSolution(Assembly assm, Separation disasm, unsigned int pos = 0xFFFFFFFF);
  void addSolution(Assembly assm, SeparationInfo disasm, unsigned int pos = 0xFFFFFFFF);

  /// Takes a solution found elsewhere for this problem (the same problem in
  /// another copy of the file: a merge's) as one of its own, at `pos`
  /// (default: the end): it keeps its assembly and solution numbers, its
  /// take-apart and its kept XML, and gets a new id of this problem's (its
  /// disassembly stamp starts anew). Whatever the problem's state, which is
  /// the caller's to keep right. The id it got.
  std::uint64_t adoptSolution(Solution solution, unsigned int pos = 0xFFFFFFFF);

  /// Sets the full disassembly of a saved solution in place of whatever it
  /// had (an analysis's result), and stamps it with a new id of the
  /// problem's (Solution::getDisassemblyStamp), so that the solution reads
  /// as changed though its own id stays. The list itself is as it was
  /// (solutionsVersion() does not move).
  void setSolutionDisassembly(unsigned int sol, Separation disasm);

  /// Removes one saved solution.
  void removeSolution(unsigned int sol);
  /// Removes one saved solution and gives it back, as it was.
  [[nodiscard]] Solution takeSolution(unsigned int sol);
  /// Removes the saved solutions for which gone(index, solution) holds, in
  /// one pass over the list (removeSolution moves every later solution, so
  /// a loop of it is the square of the list); the others keep their order.
  /// The number removed.
  std::size_t removeSolutionsIf(
      const std::function<bool(std::size_t index, const Solution& solution)>& gone);

  /// Gives the solutions that have none an id (Solution::getId), in list
  /// order: the file reader calls it for the solutions it read.
  void assignSolutionIds();

  /// Sorts the solutions: 0 by assembly number, 1 by level, 2 by moves,
  /// 3 by the pieces used.
  void sortSolutions(int by);

  /// sortSolutions(by), but cheap when the list was sorted that way before
  /// and solutions were only added or removed since.
  void keepSolutionsSorted(int by);

  /// Sorts by the solver's "sort by" choice, highest first: 0 unsorted (by
  /// solution and assembly number), 1 moves, 2 level, 3 rotations.
  void sortSolutionsBySolverMethod(int method);

  /// True when solutions were found with rotation take-apart: they are
  /// written as <solutionsWithRotations>, which older versions skip.
  [[nodiscard]] bool getSolutionsWithRotations() const { return solutionsWithRotations_; }
  void setSolutionsWithRotations(bool v) { solutionsWithRotations_ = v; }

  /// The Solver tab settings of this problem, as name/value pairs. Only
  /// stored here; the front end decides what they mean.
  [[nodiscard]] const std::map<std::string, std::string>& getSolverOptions() const {
    return solverOptions_;
  }
  void setSolverOptions(const std::map<std::string, std::string>& o) { solverOptions_ = o; }

  /// The game played by hand on this problem that the file keeps, as its
  /// <play> element (an empty text for none): what the reader gave and
  /// the document's last save wrote. The game as it is played is the
  /// document's (app::Document::setPlayState), which the writers are
  /// given. Not part of what the problem is: no edit drops it, and setting
  /// it is no edit.
  [[nodiscard]] const PlayGame& getPlayState() const { return playState_; }
  void setPlayState(PlayGame game) { playState_ = std::move(game); }
  /// The longest play state a file's reader keeps (a longer one is
  /// dropped) and the engine takes. A game's moves file is a few bytes a
  /// cell of the board and a few dozen a move.
  static constexpr std::size_t kMaxPlayStateBytes = std::size_t{16} << 20;
  /// The most moves a game may count (PlayGame::moves): each takes more
  /// than a byte of the longest text.
  static constexpr std::int64_t kMaxPlayMoves = std::int64_t{16} << 20;

  /// File content of the problem element this version does not model
  /// (e.g. <stacking>).
  [[nodiscard]] const PreservedXml& preserved() const { return preserved_; }
  [[nodiscard]] PreservedXml& preserved() { return preserved_; }

 private:
  friend struct ProblemFileAccess;  // the .xmpuzzle reader (shapelogic/io)

  /// The problem was edited: what solving found no longer holds.
  void editProblem();

  void setShapeMaximumUnchecked(unsigned int shapeId, unsigned int count);
  void setShapeMinimumUnchecked(unsigned int shapeId, unsigned int count);
  /// Drops the discs of the stacks that are no longer pieces (trimStacks).
  void trimStacks();
  void eraseSolution(std::size_t s);
  /// The saved list changed (solutionsVersion()).
  void touchSolutions() { solutionsVersion_++; }

  std::string name_;
  /// See getUid(); saved as the problem's uid attribute.
  std::uint64_t uid_ = 0;
  std::vector<std::uint64_t> history_;
  std::vector<Part> parts_;
  unsigned int result_ = kNoShape;
  unsigned int goal_ = kNoShape;

  std::vector<Solution> solutions_;
  /// The id the next solution gets (runtime only, not saved).
  std::uint64_t nextSolutionId_ = 1;
  /// Moves with every change of solutions_ (runtime only, not saved).
  std::uint64_t solutionsVersion_ = 0;
  /// What keepSolutionsSorted knows: the first sortedUpTo_ solutions are in
  /// sortSolutions(sortedBy_) order; -1 when nothing is known.
  int sortedBy_ = -1;
  std::size_t sortedUpTo_ = 0;

  std::vector<PendingAssembly> pending_;
  /// See otherTilts().
  std::vector<TiltResult> otherTilts_;
  bool solutionsWithRotations_ = false;
  std::map<std::string, std::string> solverOptions_;
  PlayGame playState_;
  std::set<std::uint32_t> colorConstraints_;

  ProblemState state_ = ProblemState::Unsolved;
  std::uint64_t numAssemblies_ = 0;
  std::uint64_t numSolutions_ = 0;
  std::string assemblerState_;
  std::string assemblerVersion_;
  std::uint64_t usedMs_ = 0;
  std::uint64_t searched_ = 0;
  std::uint64_t searchDepth_ = 0;
  std::uint64_t triedApart_ = 0;
  unsigned int slideGrid_ = 0;
  std::vector<std::uint64_t> slideLevelMs_;
  SlideCutTime slideCut_;
  unsigned int maxHoles_ = kNoMaxHoles;

  unsigned int rodSetId_ = stacking::kNoRodSet;
  stacking::StackMap startMap_;
  stacking::StackMap goalMap_;

  SlideMarks slideMarks_;

  PreservedXml preserved_;
};

}  // namespace sl
