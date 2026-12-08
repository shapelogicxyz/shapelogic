// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The keys a merge of two puzzles compares their parts by (merge.h): a
/// shape's content, a problem's definition as text, and a solution's key.
/// Each is worked out against one puzzle's own parts, with the places of
/// the other puzzle mapped into the first's (MergeMaps), so that a key
/// depends on what a part is and never on where it stands in its list.

#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <compare>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sl::app {

/// A 128-bit key: two parts with equal keys are taken as the same (a
/// shape's content, a solution). Ordered, so that a problem's keys are
/// kept as a sorted vector.
struct MergeKey {
  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
  auto operator<=>(const MergeKey&) const = default;
};

/// Makes a MergeKey of the numbers and texts given it, in their order.
class MergeHasher {
 public:
  void u64(std::uint64_t v) {
    hi_ = (hi_ ^ v) * 0x9E3779B97F4A7C15ULL;
    hi_ ^= hi_ >> 32;
    lo_ = (lo_ ^ (v + 0x632BE59BD9B4E019ULL)) * 0xC2B2AE3D27D4EB4FULL;
    lo_ ^= lo_ >> 29;
  }
  void i64(std::int64_t v) { u64(static_cast<std::uint64_t>(v)); }
  /// The bytes and their count (so that two texts one after the other never
  /// read as one).
  void text(std::string_view s);
  [[nodiscard]] MergeKey value() const;

 private:
  std::uint64_t hi_ = 0x243F6A8885A308D3ULL;
  std::uint64_t lo_ = 0x13198A2E03707344ULL;
};

/// "No place": an entry of a PlaceMap whose part the other puzzle lacks.
inline constexpr unsigned int kNoPlace = 0xFFFFFFFF;

/// The places of one list of B (the puzzle merged in) in A (the open one):
/// entry b is the place in A of the part that stands for B's part b, or
/// kNoPlace where A has none. Colors by place too (place 0 is color number
/// 1).
using PlaceMap = std::vector<unsigned int>;

/// Where B's parts stand in A: what every number of B that names a part
/// goes through before it is compared with A's or enters A.
struct MergeMaps {
  PlaceMap shapes;
  PlaceMap colors;
  PlaceMap rodSets;
  /// B's picture ids (PuzzleImage::id) to A's, for the pictures A has.
  std::map<unsigned int, unsigned int> pictures;
};

/// A shape's content: its size and its cells, each cell's state and, unless
/// it is empty, its color: what decides where pieces go. Neither its
/// hotspot nor any attribute. `colors` maps the shape's color places into
/// the other puzzle's (a shape of B: MergeMaps::colors; a color it does not
/// reach or maps to kNoPlace stays apart from every color of A); empty for
/// a shape of A, whose colors stand as they are.
[[nodiscard]] MergeKey shapeContentKey(const Voxel& shape, std::span<const unsigned int> colors = {});

/// The name of a color the other puzzle lacks (DefinitionNames::colors).
inline constexpr std::uint64_t kNoName = ~std::uint64_t{0};

/// What a problem's definition text calls the parts it names, by their
/// places in the problem's puzzle: two parts of two puzzles that stand for
/// the same thing are given the same name, any other part a name of its
/// own. A color only one puzzle has is named kNoName, and the color rules
/// that name it are left out of the text: no cell of a shape both puzzles
/// have is of that color, so such a rule changes nothing of a problem both
/// have (and every problem gets one with each new color).
struct DefinitionNames {
  std::vector<std::uint64_t> shapes;
  std::vector<std::uint64_t> colors;
  std::vector<std::uint64_t> rodSets;
};

/// A problem's definition as text (io::problemDefinitionText): its pieces
/// with their counts and groups, result, goal, hole limit, color rules,
/// stacks and slide marks, and the XML kept for it; not its name, uid,
/// results, Solver settings or game. Every shape, color and rod set is
/// written by its name in `names`, so two problems of two puzzles have the
/// same text exactly when they are the same problem over the same parts.
[[nodiscard]] std::string problemDefinitionText(const Puzzle& puzzle, const Problem& problem,
                                                const DefinitionNames& names);

/// The key of each saved solution of a problem, in the list's order: two
/// solutions of problems with equal definitions are the same solution when
/// their keys are equal.
///
/// Until stage 2 of docs/PLAN_REVIEW/MERGE-PUZZLE-FILES-PLAN.md this is a
/// stand-in: the raw placements (each piece's transformation and position),
/// which tells the same solution found twice in copies of one file whose
/// hotspots agree, and nothing of rotations, mirrors, interchangeable
/// pieces or the moves of a sliding or stacking solution.
[[nodiscard]] std::vector<MergeKey> solutionKeys(const Puzzle& puzzle, const Problem& problem);

}  // namespace sl::app
