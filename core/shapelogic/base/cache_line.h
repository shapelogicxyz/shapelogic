// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Memory that no other thread's data shares a cache line with. What one
/// thread writes for every step of its work (a search thread's scratch
/// arrays) must not lie in a cache line another thread reads or writes as
/// often: each write then takes the line from the other core (false
/// sharing). The system's allocator packs small arrays side by side, eight
/// 8-byte ones to a line, and which threads' arrays end up together changes
/// from run to run and from build to build, so the speed of a search with
/// many threads did too (by 10 to 25 % on a sliding search with ten).

#include <cstddef>
#include <memory>
#include <new>
#include <utility>
#include <vector>

namespace sl {

/// The size of a cache line where it is largest among the machines the
/// program runs on (128 bytes on Apple silicon, 64 on x86-64). A constant
/// of the program's own: std::hardware_destructive_interference_size is not
/// in every standard library it builds with, and is the compiler's guess.
inline constexpr std::size_t kCacheLine = 128;

/// An allocator whose every allocation begins on a cache line and has the
/// lines it lies in to itself, for the arrays a thread writes all the time
/// (CacheLineVector). An array costs kCacheLine bytes or more, so it is for
/// a thread's few scratch arrays, not for data kept in numbers.
template <class T>
class CacheLineAllocator {
 public:
  using value_type = T;

  CacheLineAllocator() noexcept = default;
  /// The same allocator for another type (what a container rebinds to;
  /// implicit, as an allocator's converting constructor must be).
  template <class U>
  CacheLineAllocator(const CacheLineAllocator<U>& /*other*/) noexcept {}

  /// Room for n objects, on whole cache lines.
  [[nodiscard]] T* allocate(std::size_t n) {
    static_assert(alignof(T) <= kCacheLine);
    if (n > (static_cast<std::size_t>(-1) - kCacheLine) / sizeof(T)) {
      throw std::bad_array_new_length();
    }
    const std::size_t bytes = (n * sizeof(T) + kCacheLine - 1) / kCacheLine * kCacheLine;
    return static_cast<T*>(::operator new(bytes, std::align_val_t{kCacheLine}));
  }

  /// Gives back what allocate(n) returned.
  void deallocate(T* p, std::size_t /*n*/) noexcept {
    ::operator delete(p, std::align_val_t{kCacheLine});
  }
};

/// Any two allocators of the kind are interchangeable: they hold nothing.
template <class T, class U>
[[nodiscard]] bool operator==(const CacheLineAllocator<T>& /*a*/,
                              const CacheLineAllocator<U>& /*b*/) noexcept {
  return true;
}

/// A vector whose elements lie in cache lines of their own (see
/// CacheLineAllocator): a scratch array one thread writes all the time.
template <class T>
using CacheLineVector = std::vector<T, CacheLineAllocator<T>>;

/// One object in cache lines of its own, on the heap: what a thread writes
/// all the time besides its arrays (a search thread's mover, its builder of
/// runs), made one after the other for the threads, which would lie side by
/// side. `CacheLineBox<T>::make(args...)` is the only way to one: an object
/// aligned beyond what the platform aligns by itself must never be a local
/// variable (not every compiler the program builds with realigns the stack
/// for it: mingw-w64's GCC above 16 bytes), so T carries no alignment of its
/// own and may be a local anywhere, and the box cannot be one.
template <class T>
class alignas(kCacheLine) CacheLineBox {
  // (make alone can name it)
  struct HeapOnly {
    explicit HeapOnly() = default;
  };

 public:
  /// A T made of `args`, in a box on the heap.
  template <class... Args>
  [[nodiscard]] static std::unique_ptr<CacheLineBox> make(Args&&... args) {
    return std::make_unique<CacheLineBox>(HeapOnly{}, std::forward<Args>(args)...);
  }

  /// What make calls.
  template <class... Args>
  explicit CacheLineBox(HeapOnly /*made*/, Args&&... args) : value(std::forward<Args>(args)...) {}

  /// Never copied or moved: a copy would be a box outside the heap.
  CacheLineBox(const CacheLineBox&) = delete;
  /// Never assigned, as it is never copied.
  CacheLineBox& operator=(const CacheLineBox&) = delete;
  ~CacheLineBox() = default;

  /// The object.
  T value;
};

}  // namespace sl
