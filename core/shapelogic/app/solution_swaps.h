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

#include "shapelogic/app/background_job.h"
#include "shapelogic/base/error.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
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
  /// The turn shows the solution as in a mirror: the turn is a mirror of
  /// the grid, or, on the cube grid, the result is one cell thick along
  /// one axis (a flat layout) and the turn turns that axis round, which
  /// shows the layout's mirror image in its plane (a mirror that turns
  /// that axis round shows it turned in its plane, and is not).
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
  /// the list's order (or the order findSwapsInOrder was given), the
  /// groups in the order of their first solutions. A group's first
  /// solution stays, its others are the ones to remove.
  std::vector<std::vector<unsigned int>> groups;
  /// One for each solution to remove, in the same order: the link that put
  /// it in its group.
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

/// findSwaps with the list taken in `order` (the saved list's places, each
/// once: the order the list is shown in, so that the first of each group
/// in it stays); empty: the list's own order. The groups and the links are
/// in that order, and name the solutions by their places in the list.
/// `InvalidArgument` when `order` is not the list's places each once.
[[nodiscard]] Result<SwapGroups> findSwapsInOrder(const Puzzle& puzzle, const Problem& problem,
                                                  unsigned int limit,
                                                  std::span<const unsigned int> order,
                                                  const StopToken& stop = {},
                                                  const std::function<void(double)>& progress = {});

/// How much work findSwaps has on `problem`: its saved solutions times the
/// turns times the sets of 1 to `limit` of its pieces (every piece taken
/// for placed). A caller runs it in the background above some 10 million.
[[nodiscard]] double swapComparisons(const Puzzle& puzzle, const Problem& problem,
                                     unsigned int limit);

/// The bound of swapComparisons up to which the engine answers in its
/// reply: 0.1 to 0.2 s in the release build (7 to 11 ns a comparison, timed
/// on made-up lists of 2,000 to 10,000 solutions of 12 to 30 pieces; 17 ns
/// on a solve's list of few, long groups: 5,952 assemblies of 20 dominoes);
/// a longer list is compared by a SwapSearch, with progress and a stop. The
/// table of keys takes some 14 bytes for each set of pieces of each
/// solution (the comparisons over the turns): 140 MB at the bound.
inline constexpr double kSwapComparisonsInPlace = 1e7;

/// findSwapsInOrder on a thread of its own, with its progress and a stop:
/// how a long list is compared without holding up the caller. It works on
/// a copy of the problem and the shapes it names, made by the constructor,
/// so the document may change or go meanwhile.
class SwapSearch final : public BackgroundJob {
 public:
  /// Starts at once, on a copy of `problem` (of `puzzle`, read while no
  /// solve writes it: Document::readProblem) and of the puzzle's shapes.
  SwapSearch(const Puzzle& puzzle, const Problem& problem, unsigned int limit,
             std::vector<unsigned int> order);
  /// Stops and waits.
  ~SwapSearch() override;
  SwapSearch(const SwapSearch&) = delete;
  SwapSearch& operator=(const SwapSearch&) = delete;

  /// How far it is, 0 to 1. Any thread.
  [[nodiscard]] double progress() const { return progress_.load(std::memory_order_relaxed); }
  /// Once it has ended (active() is false), once: the groups, or why there
  /// are none (findSwapsInOrder's errors, `InvalidState` when stopped;
  /// `Internal` with what an exception said).
  [[nodiscard]] Result<SwapGroups> take();
  /// The copy it compares (its problem 0 the problem), which the groups'
  /// places are of: read once it has ended.
  [[nodiscard]] const Puzzle& puzzle() const { return *puzzle_; }

 private:
  void run() override;

  std::unique_ptr<Puzzle> puzzle_;
  unsigned int limit_;
  std::vector<unsigned int> order_;
  std::atomic<double> progress_{0};
  /// What findSwapsInOrder answered; under mutex_.
  Result<SwapGroups> end_;
};

namespace detail {

/// findSwapsInOrder with the pieces' hash values cut to the bits of
/// `hashMask`: a test's way to make them collide. The groups must not
/// depend on it (a pair found by hash is compared piece by piece before it
/// is linked).
[[nodiscard]] Result<SwapGroups> findSwapsHashed(const Puzzle& puzzle, const Problem& problem,
                                                 unsigned int limit, std::uint64_t hashMask,
                                                 const StopToken& stop,
                                                 const std::function<void(double)>& progress,
                                                 std::span<const unsigned int> order = {});

}  // namespace detail

}  // namespace sl::app
