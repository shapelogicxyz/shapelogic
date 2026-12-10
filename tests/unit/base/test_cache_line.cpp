// SPDX-License-Identifier: GPL-3.0-or-later
// Arrays and single objects on cache lines of their own
// (base/cache_line.h): what keeps one search thread's scratch out of the
// lines another thread writes.
#include "shapelogic/base/cache_line.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using sl::CacheLineBox;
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

namespace {

// What a search thread keeps beside its arrays: small, with no alignment of
// its own, so it may be a local variable anywhere.
struct Scratch {
  Scratch(int first, std::string name) : first(first), name(std::move(name)) {}
  int first;
  std::string name;
};

}  // namespace

TEST_CASE("cache line boxes: each object on lines of its own, made on the heap alone",
          "[base][cacheline]") {
  // the alignment is the box's, never the object's: an object aligned
  // beyond the platform's own must not be a local variable (mingw-w64's
  // GCC does not realign the stack for it)
  static_assert(alignof(Scratch) <= alignof(std::max_align_t));
  static_assert(alignof(CacheLineBox<Scratch>) == kCacheLine);
  static_assert(sizeof(CacheLineBox<Scratch>) % kCacheLine == 0);
  // no local, member or array element of the kind: only make() builds one
  static_assert(!std::is_default_constructible_v<CacheLineBox<int>>);
  static_assert(!std::is_constructible_v<CacheLineBox<int>, int>);
  static_assert(!std::is_constructible_v<CacheLineBox<Scratch>, int, std::string>);
  static_assert(!std::is_copy_constructible_v<CacheLineBox<Scratch>>);
  static_assert(!std::is_move_constructible_v<CacheLineBox<Scratch>>);

  // as a level search makes its threads' movers: one after the other
  std::vector<std::unique_ptr<CacheLineBox<Scratch>>> boxes;
  for (int i = 0; i < 64; i++) {
    boxes.push_back(CacheLineBox<Scratch>::make(i, "thread " + std::to_string(i)));
  }
  std::set<std::uintptr_t> taken;
  for (int i = 0; i < 64; i++) {
    const CacheLineBox<Scratch>& box = *boxes[static_cast<std::size_t>(i)];
    const auto first = reinterpret_cast<std::uintptr_t>(&box);
    CHECK(first % kCacheLine == 0);
    CHECK(reinterpret_cast<std::uintptr_t>(&box.value) == first);
    for (std::uintptr_t a = first; a < first + sizeof(box); a += kCacheLine) {
      CHECK(taken.insert(a / kCacheLine).second);
    }
    CHECK(box.value.first == i);
    CHECK(box.value.name == "thread " + std::to_string(i));
  }
}
