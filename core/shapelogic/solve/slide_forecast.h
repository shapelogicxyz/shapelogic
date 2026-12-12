// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// How long a slide search will take to go deeper: from the time each move
/// deep took so far, the rate the times grow at, and from it the time of
/// every move to come and how long until the search is that deep (the
/// Solver's Performance Analysis); and of the move under way, what a pause
/// now would lose and keep, and how long the move has left (the Solver's
/// Pause question).

#include "shapelogic/solve/slide_phase.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace sl::sliding {

/// The forecast is given at every this-many moves deep...
inline constexpr std::uint64_t kForecastEvery = 5;
/// ...from the first multiple of kForecastEvery past the search's depth,
/// with this many more after it (58 moves deep: 60 to 110).
inline constexpr std::uint64_t kForecastAhead = 10;
/// The growth is measured over the last this-many moves that took
/// measurable time.
inline constexpr unsigned int kForecastWindow = 5;
/// A move that took less than this many milliseconds is too short to time:
/// it plays no part in the growth.
inline constexpr std::uint64_t kMeasurableMs = 20;
/// Times are told up to a thousand years; longer ones are that.
inline constexpr std::uint64_t kForecastMaxMs = 31557600000000ULL;

/// The forecast for one depth.
struct SlideEstimate {
  /// Moves deep.
  std::uint64_t depth = 0;
  /// How long that move will take.
  std::uint64_t levelMs = 0;
  /// How long until the search has searched that deep, from now.
  std::uint64_t fromNowMs = 0;
};

/// What a slide search's level times say of its future.
struct SlideForecast {
  /// The moves searched to (the times known).
  std::uint64_t depth = 0;
  /// How long each move took: levelMs[k] is move k + 1 (sl::kUntimedMs
  /// for one whose time is not known).
  std::vector<std::uint64_t> levelMs;
  /// How long the move under way has run so far; 0 when none is.
  std::uint64_t runningMs = 0;
  /// Each move's time over the one before (the geometric mean of the
  /// last kForecastWindow ratios of measurable moves); 0 when fewer than
  /// two measurable moves follow one another (untimed moves are none),
  /// and there are no estimates.
  double growth = 0;
  /// Every kForecastEvery moves past depth: the first multiple of it and
  /// the kForecastAhead after it.
  std::vector<SlideEstimate> estimates;
};

/// The forecast from the times of the moves searched (levelMs[k], move
/// k + 1; untimed ones, such as those of a search paused before the times
/// were kept, play no part) and how long the move under way has run. From
/// the newest timed move, each move takes the one before's time times the
/// growth; the next one to search, at least as long as it has run.
[[nodiscard]] SlideForecast slideForecast(const std::vector<std::uint64_t>& levelMs,
                                          std::uint64_t runningMs);

/// How long the forecast gives the move after those timed: the newest timed
/// move's time times the growth (once for each untimed move between); 0
/// when there is no growth. Not raised to how long the move has run, as
/// slideForecast's estimates are.
[[nodiscard]] std::uint64_t slideNextLevelMs(const std::vector<std::uint64_t>& levelMs);

/// What the time the move under way has left was worked out from
/// (SlideMoveEstimate::leftFrom).
enum class SlideLeftFrom : std::uint8_t {
  /// Not known.
  None,
  /// How far the pass under way has got through the level it expands.
  Progress,
  /// How far the part after the expansion has got: the merge into the
  /// visited sets, the pass's merges, or the pass for the goal.
  Phase,
  /// What the moves before it took, less the time the move has run: the
  /// last whole level of the same end of the search (else the other's), by
  /// the sizes of the two levels, where this session has timed one; else
  /// what the forecast gives the move from how the moves' times grow
  /// (slideNextLevelMs).
  Growth,
};

/// A rate is taken from a part of a move only once the part has run this
/// long, and (the expansion, the merges, the pass for the goal; not the
/// merge into the visited sets) once one in this many of its work is done:
/// 5 s and 2%.
inline constexpr std::uint64_t kMoveRateMs = 5000;
inline constexpr std::uint64_t kMoveRateShare = 50;

/// How the time of a whole level split: its expansions (every pass's
/// together, the threads' writing not counted), the writing of what the
/// expansions reached (the runs the threads write as their share of the
/// memory fills and once the level is expanded: every pass's together), its
/// passes' merges (together), what followed its last pass to the level's end
/// (the parts joined, the level written: the tail), the passes it was made
/// in (0 for none known), and the arrangements of the level expanded. The
/// wait for the merge into the visited sets is in none of them (it is told
/// by its own progress), nor is anything between two moves (the search saved,
/// sets written, the wait for the offload folder). Kept for each end's last
/// level of a search as long as the session carries that search on, across
/// its runs; not saved (SlideMoveTell).
struct SlideLevelSplit {
  std::uint64_t expandMs = 0;
  std::uint64_t mergeMs = 0;
  unsigned int passes = 0;
  std::uint64_t tailMs = 0;
  std::uint64_t writeMs = 0;
  std::uint64_t level = 0;
};

/// The move the level search has under way, as slideMoveEstimate takes it:
/// made-up values in the tests, the level search's counts in a solve
/// (SlideMoveTell, SlidePhaseProgress).
struct SlideMoveNow {
  /// Where the move stands; None with no move under way.
  SlideMoveStage stage = SlideMoveStage::None;
  /// Whether a pause now would cut the move short (the level search knows:
  /// not once every block of its last pass is taken and the merge into the
  /// visited sets beside it is whole, and not between two moves).
  bool cut = false;
  /// How long the move has run: since it began (the search's saves, the
  /// sets written and the wait for the offload folder between two moves are
  /// no part of it).
  std::uint64_t runningMs = 0;
  /// The pass under way, from 1, of how many the level is made in (1 of 1:
  /// made at once).
  unsigned int pass = 1;
  unsigned int passes = 1;
  /// The arrangements the pass under way has expanded, of the level's; and
  /// of those, the ones a run before this one expanded, which a pause kept
  /// (SlideMoveTell::State::takenUp): done from the pass's start, so no
  /// work of expandMs.
  std::uint64_t done = 0;
  std::uint64_t total = 0;
  std::uint64_t takenUp = 0;
  /// The pass's expansion: how long it has run (Expanding), or took, the
  /// threads' writing of their runs not counted; and that writing so far
  /// (it goes on once the level is expanded, until the merges begin). Both
  /// as time of the move: the threads' time over the threads.
  std::uint64_t expandMs = 0;
  std::uint64_t writeMs = 0;
  /// The merge into the visited sets beside the move's first pass: the
  /// arrangements it has gone through of those it has to, and how long it
  /// has run (since the pass began). Total 0 with none, or once it is whole.
  std::uint64_t visitedDone = 0;
  std::uint64_t visitedTotal = 0;
  std::uint64_t visitedMs = 0;
  /// Merging: the pass's merges, the arrangements through of those to go
  /// through, and how long they have run. Goal: the same of the pass for
  /// the goal.
  std::uint64_t phaseDone = 0;
  std::uint64_t phaseTotal = 0;
  std::uint64_t phaseMs = 0;
  /// The passes of this move done: how many, and how long their expansions,
  /// their writing and their merges took together.
  unsigned int passesDone = 0;
  std::uint64_t doneExpandMs = 0;
  std::uint64_t doneWriteMs = 0;
  std::uint64_t doneMergeMs = 0;
  /// The split of the last whole level of the end the move expands, and of
  /// the other end's (the ends take turns).
  SlideLevelSplit same;
  SlideLevelSplit other;
  /// What the forecast gives the move (slideNextLevelMs); 0 when not known.
  std::uint64_t forecastMs = 0;
  /// Whether a pause now would keep the move's work so far beside the
  /// saved search (SLIDE-PAUSE-KEEP-WORK-PLAN, group D; SlideMoveTell::
  /// State::keeps): in its expansion, the visited wait and an earlier
  /// pass's merges, where the search has a work folder and the pass is one
  /// it keeps; not in the pass for the goal.
  bool keeps = false;
  /// What that work takes, about: the bytes of the passes done and of the
  /// runs taken up or written in the pass under way, as they stand
  /// (SlideMoveTell::State::keptBytes); and the bytes of keys the pass's
  /// threads hold, which a pause writes first (the flush: heldBytes).
  std::uint64_t keptBytes = 0;
  std::uint64_t heldBytes = 0;
  /// The time runs before this one spent on the move, whose work this run
  /// went on from (the time held in the work their pauses kept: the
  /// problem's cut time's keptMs, Problem::getSlideCut); 0 where it went
  /// on from none, as after that work was dropped.
  std::uint64_t earlierMs = 0;
};

/// How fast a pause's flush writes the keys the threads hold, in bytes of
/// keys a millisecond: about a gigabyte a second (D.2 measured 1.2 on ten
/// threads), as the app's Saving dialog reckons before it has timed one.
inline constexpr std::uint64_t kFlushBytesPerMs = 1000000;

/// What a pause now would keep of the move under way (SlideMoveEstimate::
/// kept): the work of the move so far, as time (this run's and the runs'
/// before it whose work it went on from) and as disk, about (what the
/// threads hold still counted as keys, before a file compresses them).
struct SlideMoveKept {
  std::uint64_t workMs = 0;
  std::uint64_t bytes = 0;
};

/// What a pause now would lose and keep of the move under way, and how long
/// the move has left.
struct SlideMoveEstimate {
  /// Whether a pause now cuts the move short: Continue goes on with it from
  /// what the pause kept (kept), or makes it again from its start.
  bool cut = false;
  /// The work a pause now throws away. Where it keeps the move's work
  /// (kept): the flush of what the threads hold, at kFlushBytesPerMs, in
  /// the expansion; the merge into the visited sets so far, in the visited
  /// wait (made again at Continue, the expansion kept); nothing in an
  /// earlier pass's merges. Where it cuts and keeps nothing: the move's time
  /// so far. Else 0. Never more than the move's time so far.
  std::uint64_t lostMs = 0;
  /// What the pause keeps of the move, where it cuts it and keeps its work;
  /// none otherwise.
  std::optional<SlideMoveKept> kept;
  /// The time to the move's end (the save after it not counted), when it
  /// can be told, and what from. Never 0: a move under way whose parts give
  /// nothing more is not known.
  std::optional<std::uint64_t> leftMs;
  SlideLeftFrom leftFrom = SlideLeftFrom::None;
};

/// The estimate for the move under way; with none (between two moves)
/// nothing is lost and nothing told. The time left is worked out from the
/// first of these that gives every part of it, and more than nothing:
/// - Progress (while a pass expands, and while its threads write what they
///   hold once it is expanded): the pass's expansion left at its rate (or as
///   long as an earlier pass of the level took), the threads' writing not
///   counted in the rate; the writing left, the pass's whole writing being
///   to its expansion as that of the passes done was, or the last whole
///   level's (the same end's, else the other's; with neither, as this pass's
///   so far); the merge into the visited sets beside it at its own rate,
///   where that ends later; a later pass's expansion and writing as long as
///   this one's; each pass's merges as long as those of the passes done, or
///   as the last whole level's merges were against its expansion; and what
///   follows the last pass, as that level's tail was against its expansion.
/// - Phase (the wait for the merge into the visited sets, a pass's merges,
///   the pass for the goal): the part's rest, then the passes after it as
///   above. The wait and the goal's pass go at their own rate (the wait no
///   shorter than the writing left beside it); the merges as long as those
///   before them took (as above), less the time they have run, and no less
///   than their own counts give (a merge in stages counts a stage only once
///   it begins, so its rate alone tells too little).
/// - Growth: what the moves before give the move, less the time it has run,
///   while that is above 0 (and never less than the parts Progress or Phase
///   could tell): the last whole level's time by the sizes of the two
///   levels, else the forecast's.
/// Otherwise it is not known: the first moves of a session, a move past
/// what the moves before give it before its counts say enough, merges that
/// have outrun the time they were given while their counts say nothing.
///
/// What a pause loses and keeps is told apart from the time left: lostMs
/// and kept, as SlideMoveEstimate says.
[[nodiscard]] SlideMoveEstimate slideMoveEstimate(const SlideMoveNow& now);

}  // namespace sl::sliding
