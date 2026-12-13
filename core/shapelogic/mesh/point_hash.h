// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// A hash table from points (N floats) to numbers: how VertexList and
/// toDrawMesh find a point they have seen. It replaced the std::map they
/// had (keyed by the floats' exact order), which was most of a mesh's time.

#include "shapelogic/base/assert.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace sl::mesh {

/// Points of N floats to uint32 numbers, open addressing with linear
/// probing. Two points are the same exactly when the old std::map's
/// lexicographic float order held them equivalent: every coordinate
/// compares equal, so -0.0 and 0.0 are one value. Keys are the floats'
/// bit patterns with -0.0 turned into 0.0; a NaN (no mesh corner is one)
/// is one value too, where the map's order had none.
template <std::size_t N>
class PointHash {
 public:
  /// Room for `n` points before the table grows.
  void reserve(std::size_t n) {
    std::size_t cap = 16;
    // at most half full
    while (cap < 2 * n) {
      cap *= 2;
    }
    if (cap > slots_.size()) {
      rehash(cap);
    }
  }

  /// The number stored for point `p`, or else `fresh`, stored for it now.
  /// `.second` is true when `p` was new.
  std::pair<std::uint32_t, bool> findOrAdd(const std::array<float, N>& p, std::uint32_t fresh) {
    SL_ASSERT(fresh != kEmpty);
    if (2 * (size_ + 1) > slots_.size()) {
      rehash(slots_.empty() ? 16 : 2 * slots_.size());
    }
    Key k{};
    for (std::size_t i = 0; i < N; i++) {
      k[i] = bits(p[i]);
    }
    const std::size_t mask = slots_.size() - 1;
    for (std::size_t s = hash(k) & mask;; s = (s + 1) & mask) {
      Slot& slot = slots_[s];
      if (slot.value == kEmpty) {
        slot.key = k;
        slot.value = fresh;
        size_++;
        return {fresh, true};
      }
      if (slot.key == k) {
        return {slot.value, false};
      }
    }
  }

 private:
  using Key = std::array<std::uint32_t, N>;
  static constexpr std::uint32_t kEmpty = 0xFFFFFFFFU;

  struct Slot {
    Key key{};
    std::uint32_t value = kEmpty;
  };

  static std::uint32_t bits(float f) {
    if (f == 0.0F) {
      return 0;
    }
    if (std::isnan(f)) {
      return 0x7FC00000U;
    }
    return std::bit_cast<std::uint32_t>(f);
  }

  // The words mixed one by one, then finished as splitmix64 does: the
  // corners of a grid have regular bit patterns, so the low bits the
  // table uses must depend on all of them.
  static std::size_t hash(const Key& k) {
    std::uint64_t h = 0;
    for (const std::uint32_t w : k) {
      h = (h ^ w) * 0x9E3779B97F4A7C15ULL;
    }
    h ^= h >> 31;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 29;
    return static_cast<std::size_t>(h);
  }

  void rehash(std::size_t cap) {
    std::vector<Slot> old(cap);
    old.swap(slots_);
    const std::size_t mask = cap - 1;
    for (const Slot& o : old) {
      if (o.value == kEmpty) {
        continue;
      }
      std::size_t s = hash(o.key) & mask;
      while (slots_[s].value != kEmpty) {
        s = (s + 1) & mask;
      }
      slots_[s] = o;
    }
  }

  std::vector<Slot> slots_;
  std::size_t size_ = 0;
};

}  // namespace sl::mesh
