// SPDX-License-Identifier: GPL-3.0-or-later
// Arrays on cache lines of their own (base/cache_line.h): what keeps one
// search thread's scratch out of the lines another thread writes.
#include "shapelogic/base/cache_line.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

using sl::CacheLineVector;
using sl::kCacheLine;

namespace {

// The cache lines the elements of v lie in (their numbers).
template <class T>
std::set<std::uintptr_t> linesOf(const CacheLineVector<T>& v) {
  std::set<std::uintptr_t> lines;
  const auto first = reinterpret_cast<std::uintptr_t>(v.data());
  for (std::uintptr_t a = first; a < first + v.capacity() * sizeof(T); a += sizeof(T)) {
    lines.insert(a / kCacheLine);
  }
  return lines;
}

}  // namespace

TEST_CASE("cache line vectors: every array begins on a line and shares none", "[base][cacheline]") {
  // as a search makes its threads' scratch: many small arrays, one after
  // the other, of the sizes the allocator packs eight or four to a line
  std::vector<std::unique_ptr<CacheLineVector<std::uint64_t>>> words;
  std::vector<std::unique_ptr<CacheLineVector<int>>> rows;
  for (std::size_t i = 0; i < 64; i++) {
    words.push_back(std::make_unique<CacheLineVector<std::uint64_t>>(1));
    rows.push_back(std::make_unique<CacheLineVector<int>>(6));
  }
  std::set<std::uintptr_t> taken;
  const auto apart = [&](const std::set<std::uintptr_t>& lines) {
    for (const std::uintptr_t line : lines) {
      if (!taken.insert(line).second) {
        return false;
      }
    }
    return true;
  };
  for (std::size_t i = 0; i < 64; i++) {
    CHECK(reinterpret_cast<std::uintptr_t>(words[i]->data()) % kCacheLine == 0);
    CHECK(reinterpret_cast<std::uintptr_t>(rows[i]->data()) % kCacheLine == 0);
    CHECK(apart(linesOf(*words[i])));
    CHECK(apart(linesOf(*rows[i])));
  }
}

TEST_CASE("cache line vectors: a vector like any other", "[base][cacheline]") {
  CacheLineVector<int> v;
  CHECK(v.empty());
  // grown past a line, and past several
  for (int i = 0; i < 1000; i++) {
    v.push_back(i);
    REQUIRE(reinterpret_cast<std::uintptr_t>(v.data()) % kCacheLine == 0);
  }
  REQUIRE(v.size() == 1000);
  for (int i = 0; i < 1000; i++) {
    REQUIRE(v[static_cast<std::size_t>(i)] == i);
  }
  const CacheLineVector<int> copy = v;
  CHECK(copy == v);
  CHECK(copy.data() != v.data());
  v.assign(3, 7);
  CHECK(v == CacheLineVector<int>{7, 7, 7});
  // arrays of arrays, as a mover's fills have
  CacheLineVector<CacheLineVector<unsigned int>> nested(4);
  for (CacheLineVector<unsigned int>& inner : nested) {
    inner.assign(5, 0);
    CHECK(reinterpret_cast<std::uintptr_t>(inner.data()) % kCacheLine == 0);
  }
  CHECK(reinterpret_cast<std::uintptr_t>(nested.data()) % kCacheLine == 0);
}
