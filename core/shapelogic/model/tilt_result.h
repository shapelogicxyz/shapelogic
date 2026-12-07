// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What trying a Tilted Square problem's pieces at another tilt of its tray
/// found (decision 0056): the tilts tried, and for each the assemblies of
/// the pieces over every placement of the grid at that tilt, each
/// arrangement once. A problem holds them beside its solutions
/// (Problem::otherTilts); the job that finds them is app/tilt_fit.h. New
/// code.

#include "shapelogic/model/assembly.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sl {

/// A tilt of a tray: `down` down, `over` over, in lowest terms (a straight
/// tray is 0 down 1 over), as tilted::Tray holds it.
struct TiltSlope {
  unsigned int down = 0;
  unsigned int over = 1;
  bool operator==(const TiltSlope&) const = default;
};

/// The most `over` of the tilts tried: 1 down 1 over to 1 down 6 over.
inline constexpr unsigned int kMaxOtherTiltOver = 6;

/// The tilts tried beside a tray's own, in their order: straight, then 1
/// down 1 over to 1 down kMaxOtherTiltOver over.
inline constexpr std::array<TiltSlope, kMaxOtherTiltOver + 1> kOtherTilts = {
    TiltSlope{0, 1}, TiltSlope{1, 1}, TiltSlope{1, 2}, TiltSlope{1, 3},
    TiltSlope{1, 4}, TiltSlope{1, 5}, TiltSlope{1, 6}};

/// True when `slope` is one of kOtherTilts.
[[nodiscard]] constexpr bool isOtherTilt(TiltSlope slope) {
  return (slope.down == 0 && slope.over == 1) ||
         (slope.down == 1 && slope.over >= 1 && slope.over <= kMaxOtherTiltOver);
}

/// An assembly kept of a tilt: the pieces' placements in the grid of the
/// board it was first found on, and that board's shift (the tray at this
/// tilt with a custom placement there gives the board).
struct TiltAssembly {
  Assembly assembly;
  /// Its place among the tilt's assemblies in the order found, from 0.
  std::uint64_t number = 0;
  double shiftX = 0.0;
  double shiftY = 0.0;
  bool operator==(const TiltAssembly&) const = default;
};

/// One tilt tried.
struct TiltResult {
  TiltSlope slope;
  /// Tried to the end: every board, or as far as the limit on the
  /// assemblies compared (`atLeast` then).
  bool finished = false;
  /// The boards the tray gives at this tilt, and how many of them were
  /// tried to the end.
  unsigned int boards = 0;
  unsigned int tried = 0;
  /// The assemblies found: arrangements of the pieces, one that fits on
  /// several boards counted once.
  std::uint64_t assemblies = 0;
  /// The count may be short though the tilt is finished: the limit on the
  /// assemblies compared was reached, or the boards are not every one
  /// there is (tilted::Placements::complete).
  bool atLeast = false;
  /// The assemblies kept to show, in the order found.
  std::vector<TiltAssembly> kept;
  bool operator==(const TiltResult&) const = default;

  /// About the bytes it holds, for the budget of the undo steps.
  [[nodiscard]] std::size_t byteEstimate() const {
    std::size_t bytes = sizeof(TiltResult);
    for (const TiltAssembly& a : kept) {
      bytes += sizeof(TiltAssembly) + (a.assembly.placementCount() * sizeof(Placement));
    }
    return bytes;
  }
};

}  // namespace sl
