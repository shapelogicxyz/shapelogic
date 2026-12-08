// SPDX-License-Identifier: GPL-3.0-or-later
// The keys of a merge (merge_keys.h): a shape's content, a problem's
// definition text, and the solution key's stand-in.
#include "shapelogic/app/merge_keys.h"

#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/solution.h"

#include <algorithm>
#include <cstring>

namespace sl::app {

void MergeHasher::text(std::string_view s) {
  std::size_t at = 0;
  for (; at + 8 <= s.size(); at += 8) {
    std::uint64_t w = 0;
    std::memcpy(&w, s.data() + at, 8);
    u64(w);
  }
  if (at < s.size()) {
    std::uint64_t w = 0;
    std::memcpy(&w, s.data() + at, s.size() - at);
    u64(w);
  }
  u64(s.size());
}

MergeKey MergeHasher::value() const {
  const auto finish = [](std::uint64_t h) {
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 32;
    return h;
  };
  return MergeKey{finish(hi_), finish(lo_ ^ hi_)};
}

MergeKey shapeContentKey(const Voxel& shape, std::span<const unsigned int> colors) {
  // a color of the other puzzle that this one lacks: apart from every place
  constexpr std::uint64_t kForeign = std::uint64_t{1} << 32;
  MergeHasher h;
  h.u64(shape.getX());
  h.u64(shape.getY());
  h.u64(shape.getZ());
  const unsigned int cells = shape.getXYZ();
  for (unsigned int i = 0; i < cells; i++) {
    const int state = shape.getState(i);
    if (state == Voxel::kEmpty) {
      // (an empty cell is written "_" whatever its other bits hold)
      h.u64(0);
      continue;
    }
    // the color's place + 1; 0 for the neutral color
    std::uint64_t color = shape.getColor(i);
    if (color != 0 && !colors.empty()) {
      const std::uint64_t place = color - 1;
      color = place < colors.size() && colors[place] != kNoPlace
                  ? std::uint64_t{colors[place]} + 1
                  : kForeign + place;
    }
    h.u64((color << 2) | static_cast<std::uint64_t>(state));
  }
  return h.value();
}

std::string problemDefinitionText(const Puzzle& puzzle, const Problem& problem,
                                  const DefinitionNames& names) {
  const io::PlaceNames by{names.shapes, names.colors, names.rodSets};
  const auto unnamed = [&](std::uint32_t place) {
    return place < names.colors.size() && names.colors[place] == kNoName;
  };
  const bool any = std::ranges::any_of(problem.getColorConstraints(), [&](std::uint32_t rule) {
    return unnamed(rule >> 16) || unnamed(rule & 0xFFFFU);
  });
  if (!any) {
    return io::problemDefinitionText(puzzle, problem, &by);
  }
  // without the rules of the colors the other puzzle lacks
  Problem def = problem.copyDefinition();
  for (const std::uint32_t rule : problem.getColorConstraints()) {
    if (unnamed(rule >> 16) || unnamed(rule & 0xFFFFU)) {
      def.disallowPlacement(puzzle, (rule >> 16) + 1, (rule & 0xFFFFU) + 1);
    }
  }
  return io::problemDefinitionText(puzzle, def, &by);
}

std::vector<MergeKey> solutionKeys(const Puzzle& /*puzzle*/, const Problem& problem) {
  std::vector<MergeKey> keys;
  keys.reserve(problem.getNumberOfSavedSolutions());
  for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
    MergeHasher h;
    for (const Placement& p : problem.getSavedSolution(s).getAssembly().getPlacements()) {
      h.u64(p.getTransformation());
      h.i64(p.getX());
      h.i64(p.getY());
      h.i64(p.getZ());
    }
    keys.push_back(h.value());
  }
  return keys;
}

}  // namespace sl::app
