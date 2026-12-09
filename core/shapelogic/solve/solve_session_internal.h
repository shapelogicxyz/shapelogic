// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What the files of SolveSession share (solve_session.cpp,
/// solve_session_sliding.cpp, solve_session_stacking.cpp; cleanup item
/// 21.3): the words of the notes. Internal to them.

#include "shapelogic/solve/solve_session.h"

#include <cstdint>
#include <string>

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
