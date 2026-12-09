// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The unrecognized data of a merge (internal): what each puzzle holds that
/// this version does not read (io::unrecognizedData), which the user keeps
/// or leaves out by puzzle (MergeChoices::keepUnrecognizedA and
/// keepUnrecognizedB). Kept, a piece of B's goes where it stood: into the
/// puzzle, the matched shape or problem, or with the part or the solution
/// of B that is added; none goes in twice.

#include "shapelogic/app/merge.h"
#include "shapelogic/model/xml_element.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace sl::app {

/// A shape's unknown attributes (Voxel::getExtraAttributes).
using ExtraAttributes = std::vector<std::pair<std::string, std::string>>;

/// Whether two kept elements are the same: name, attributes, text and
/// children (not the line they stood on).
[[nodiscard]] bool sameElement(const XmlElement& a, const XmlElement& b);

/// `first` with what of `second` it lacks: each attribute of a name it has
/// none of, each element it has no same one of (with its slot).
[[nodiscard]] PreservedXml unitedKept(PreservedXml first, const PreservedXml& second);
[[nodiscard]] ExtraAttributes unitedExtras(ExtraAttributes first, const ExtraAttributes& second);

/// How many pieces of `second` unitedKept would add to `first`.
[[nodiscard]] std::uint32_t freshPieces(const PreservedXml& first, const PreservedXml& second);
[[nodiscard]] std::uint32_t freshPieces(const ExtraAttributes& first,
                                        const ExtraAttributes& second);

/// The plan's MergePlan::unrecognizedA and unrecognizedB, once its items
/// are made.
void planUnrecognized(MergePlan& plan, const Puzzle& a, const Puzzle& b);

}  // namespace sl::app
