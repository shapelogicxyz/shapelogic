// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What shapelogic_cli --swaps prints: the groups of a problem's saved
/// solutions that are one another with a few similar pieces changing places
/// (app::findSwaps), and why each solution but a group's first goes, in the
/// words the Solver tab's Details use; or the same as the engine's
/// solution.swaps `found` (api/solution.json, SwapsFound).

#include "shapelogic/app/solution_swaps.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <string>

namespace sl::cli {

/// Why one removed solution is in its group, with the solutions numbered
/// from 1 in the list's order and the pieces named as the app names their
/// shapes (the name, or the label where the shape has none): "#3: #2 with
/// A and B swapped", "#34: #1 mirrored, with A and B swapped", "#k: #j
/// turned, with A moved", "#5: #1 with A, B and C rearranged"; a copy by a
/// turn alone "#k: #j turned" or "#k: #j mirrored" (as it is, which a
/// list cannot hold: "#k: #j, the same").
[[nodiscard]] std::string swapReason(const Puzzle& puzzle, const Problem& problem,
                                     const app::SwapLink& link);

/// The report as text: a line saying how many saved solutions form how many
/// groups (or that none is a swap of another), each group with the
/// solution that stays first, then swapReason for each one that goes.
[[nodiscard]] std::string swapsReportText(const Puzzle& puzzle, const Problem& problem,
                                          const app::SwapGroups& found, unsigned int limit);

/// The same as one JSON object in the engine's fields and names
/// (solution.swaps' `found`: solutionsVersion, total, remove, groups of
/// solution ids, removed with their pieces' labels and names).
[[nodiscard]] std::string swapsReportJson(const Puzzle& puzzle, const Problem& problem,
                                          const app::SwapGroups& found);

}  // namespace sl::cli
