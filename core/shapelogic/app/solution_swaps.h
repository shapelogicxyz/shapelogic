// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The saved solutions of a problem that are one another with a few similar
/// pieces changing places: what "Remove swaps of 2 similar pieces" and
/// "Remove swaps of 2 or 3 similar pieces" take for the same solution.
///
/// With a limit k (2 or 3), two saved solutions are **similar** when one of
/// them, turned by a symmetry the problem's solve drops copies by
/// (solutionSymmetry: the result's rotations, and its mirrors where mirror
/// images are dropped), has every piece but at most k lying exactly where
/// it lies in the other: the same cells and the same look (the pieces'
/// forms, SolutionKeyer::pieceForms; the pieces of one part are
/// interchangeable). The pieces that differ are placed in both, so a piece
/// placed in one solution and left out of the other never links them. One
/// piece moved (where the result leaves room) counts as well as two swapped
/// or three rearranged, and so does a copy of a solution that differs from
/// it by a turn alone (no piece: a list saved with more kept than the
/// stored settings say). Similar solutions are joined into groups through
/// each other, so two solutions of a group can differ in more pieces than
/// the limit. A solution that no longer fits the problem's pieces
/// (SolutionKeyer::fits) is in no group but its own; take-aparts play no
/// part.

#include "shapelogic/base/error.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace sl::app {

/// Why one removed solution is in its group.
struct SwapLink {
  /// The solution's place in the saved list (the one removed).
  unsigned int solution = 0;
  /// The solution of its group it is similar to: the group's first, or one
  /// that leads there link by link.
  unsigned int like = 0;
  /// The symmetry of the result that turns `like` into `solution` but for
  /// `pieces`: the grid's transformation (0: as it is; kTransformUndefined
  /// where the grid names none for a mirror followed by a rotation).
  unsigned char turn = 0;
  /// The turn is a mirror image.
  bool mirrored = false;
  /// The pieces of `solution` (in the problem's piece order) that do not
  /// lie as in `like` turned: one to the limit, ascending; none where the
  /// two are the same solution but for the turn.
  std::vector<unsigned int> pieces;
  bool operator==(const SwapLink&) const = default;
};

/// The groups of similar saved solutions of a problem.
struct SwapGroups {
  /// Every saved solution's place in the list, group by group: a group in
  /// the list's order, the groups in the order of their first solutions. A
  /// group's first solution stays, its others are the ones to remove.
  std::vector<std::vector<unsigned int>> groups;
  /// One for each solution to remove, in the list's order: the link that
  /// put it in its group.
  std::vector<SwapLink> removed;
};

/// Groups the saved solutions of `problem` that differ by at most `limit`
/// (2 or 3) pieces, in the list's order as it is now. A sliding or
/// stacking puzzle, or a problem without a valid result: every solution is
/// a group of its own.
///
/// The work grows with the solutions times the turns times the sets of 1 to
/// `limit` of the pieces (swapComparisons), so a long list takes a stop
/// token and tells how far it is (`progress`, 0 to 1, from the calling
/// thread). Errors: `InvalidArgument` for another limit; `InvalidState`
/// when stopped (no groups); `Unsupported` for a list too long to compare
/// (4 thousand million sets of pieces).
[[nodiscard]] Result<SwapGroups> findSwaps(const Puzzle& puzzle, const Problem& problem,
                                           unsigned int limit, const StopToken& stop = {},
                                           const std::function<void(double)>& progress = {});

/// How much work findSwaps has on `problem`: its saved solutions times the
/// turns times the sets of 1 to `limit` of its pieces (every piece taken
/// for placed). A caller runs it in the background above some 10 million.
[[nodiscard]] double swapComparisons(const Puzzle& puzzle, const Problem& problem,
                                     unsigned int limit);

namespace detail {

/// findSwaps with the pieces' hash values cut to the bits of `hashMask`: a
/// test's way to make them collide. The groups must not depend on it (a
/// pair found by hash is compared piece by piece before it is linked).
[[nodiscard]] Result<SwapGroups> findSwapsHashed(const Puzzle& puzzle, const Problem& problem,
                                                 unsigned int limit, std::uint64_t hashMask,
                                                 const StopToken& stop,
                                                 const std::function<void(double)>& progress);

}  // namespace detail

}  // namespace sl::app
