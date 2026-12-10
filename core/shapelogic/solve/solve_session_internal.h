// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What the files of SolveSession share (solve_session.cpp,
/// solve_session_sliding.cpp, solve_session_stacking.cpp,
/// solve_session_save.cpp; cleanup item 21.3): the words of the notes, and
/// the save copy's record of a run's start. Internal to them.

#include "shapelogic/model/problem.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/solve_session.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sl {

/// See SolveSession::saveStart_. Under resultsMutex_.
struct SolveSession::SaveStart {
  /// SavePoint, Left or BeforeRun.
  SaveCopy::Kind kind = SaveCopy::Kind::Left;
  /// Left and BeforeRun: the whole problem as the launch found it, the
  /// results an earlier solve left moved in as the launch dropped them
  /// (never copied). Null for a stacking run until it drops them: the
  /// problem itself is still as the launch found it.
  std::shared_ptr<const Problem> whole;
  /// SavePoint: the problem as the launch found it but for its saved
  /// solutions (the definition, the counts, the time, the position, the
  /// assemblies to take apart, the other tilts).
  std::shared_ptr<const Problem> bare;
  /// SavePoint: the newest solution id then (Problem::lastSolutionId):
  /// the saved solutions with an id up to it are the copy's, and no run
  /// changes one of them. `order`: their ids in the list's order then.
  /// `buried`: those the run has removed since (thinned out, past the
  /// limit, replaced by a shorter path), kept here for the copy.
  std::uint64_t mark = 0;
  std::vector<std::uint64_t> order;
  std::unordered_map<std::uint64_t, Solution> buried;
};

}  // namespace sl

namespace sl::session_detail {

/// 357913941 -> "357,913,941", for counts shown to the user.
std::string withCommas(std::uint64_t n);

/// A span of time for the log, rounded down: hours and minutes ("1 h 32
/// min", "2 h"), minutes alone below an hour ("3 min"), seconds below a
/// minute ("45 s"), and "less than a second" below one.
std::string spanWords(std::uint64_t ms);

/// Whether other solves' searches share the memory with this run's at the
/// moment (decision 0028): its own lease is one of the holders.
bool sharedNow(const SolveOptions& o);

/// The note's words for a search that stopped at its share of the memory.
std::string sharedMemoryWords(const SolveOptions& o);

}  // namespace sl::session_detail
