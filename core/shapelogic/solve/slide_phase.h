// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The parts of a move of the slide search that visit no arrangement
/// (SlidePhaseProgress in sliding_search.h, SolveProgress::slidePhase), and
/// where the move under way stands (SlideMoveTell in sliding_search.h,
/// slideMoveEstimate in slide_forecast.h).

#include <cstdint>

namespace sl::sliding {

/// What the level search does in a move when it is not expanding it: the
/// parts of a move that visit no arrangement, so that neither the count of
/// those visited nor the live preview moves while they run, deep in a big
/// search for many minutes (SlidePhaseProgress).
enum class SlidePhase : std::uint8_t {
  /// Expanding the move, or between moves: nothing more to tell.
  None,
  /// The move's arrangements all expanded, the search waits for the older
  /// levels to go into the visited sets (the merge that runs beside the
  /// expansion, on one thread; with nested slides).
  Visited,
  /// What the move reached merged into the next level, less the levels
  /// before and what is in the visited sets, and written.
  Merging,
  /// Sets in memory written to the disk to leave room for the next level.
  Writing,
  /// The search saved, so that a crash loses no more than this (autosave).
  Saving,
  /// A move of the level reaches the goal: the level is gone through again
  /// for the first arrangement that does, from which the path is read back
  /// (every run gives the same path).
  Goal,
  /// Between two levels the disk the search works on is short of room, and
  /// the search waits for its old levels to be moved to the offload folder
  /// (SlideOffload, decision 0050), which gives that room back.
  Offload,
};

/// Where the move the level search has under way stands, for what a pause
/// now would lose and how long the move has left (SlideMoveTell,
/// slideMoveEstimate). A level made in parts goes through Expanding and
/// Merging once a pass. Unlike SlidePhase, which tells a later pass's
/// expansion as work of the merge it ends in, this says what the search
/// does.
enum class SlideMoveStage : std::uint8_t {
  /// No move under way: before the search's first, or between two (the
  /// search saves itself, writes sets to the disk, waits for its offload
  /// folder); a stop here cuts nothing.
  None,
  /// A pass expands the level.
  Expanding,
  /// The pass's expansion is done; the merge into the visited sets that ran
  /// beside it is waited for (SlidePhase::Visited).
  Visited,
  /// The pass's merges: what it reached made into the next level.
  Merging,
  /// The level is gone through again for the first move to the goal
  /// (SlidePhase::Goal).
  Goal,
};

}  // namespace sl::sliding
