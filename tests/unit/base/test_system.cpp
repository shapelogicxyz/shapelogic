// SPDX-License-Identifier: GPL-3.0-or-later
#include "../scratch_dir.h"

#include "shapelogic/base/system.h"
#include "shapelogic/base/search_memory.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>

using sl::DiskBudget;
using sl::diskBudgetFor;
using sl::diskBudgetReason;
using sl::kAutoDiskBudgetMax;
using sl::test::ScratchDir;

namespace {

constexpr std::uint64_t kGB = 1000000000ULL;

// A file of `n` bytes.
void writeBytes(const std::filesystem::path& p, std::size_t n) {
  std::ofstream out(p, std::ios::binary);
  out << std::string(n, 'x');
}

}  // namespace

TEST_CASE("system: the free disk of an existing folder can be read", "[base][system]") {
  const ScratchDir dir("system_disk");
  const std::optional<std::uint64_t> free = sl::availableDiskBytes(dir.path());
  REQUIRE(free.has_value());
  CHECK(*free > 0);
}

// The report: 90 GB free on a 2 TB disk left the sliding search 1 GB,
// when the margin was a twentieth of the whole disk. The budget now goes
// by the free space alone.
TEST_CASE("system: no budget asked for is half the free space, at most 200 GB",
          "[base][system]") {
  const ScratchDir scratch("system_budget");
  const std::filesystem::path& dir = scratch.path();
  const DiskBudget b = diskBudgetFor(dir, 0);
  REQUIRE(b.free.has_value());
  CHECK(b.automatic);
  CHECK_FALSE(b.heldToFree);
  CHECK(b.bytes == std::max<std::uint64_t>(std::min(*b.free / 2, kAutoDiskBudgetMax), 1));
  CHECK_FALSE(diskBudgetReason(b).empty());
  // the search's own files there count as free to it
  const DiskBudget own = diskBudgetFor(dir, 0, 10 * kGB);
  REQUIRE(own.free.has_value());
  CHECK(*own.free >= *b.free + 10 * kGB - kGB);
}

TEST_CASE("system: a budget asked for is given, but held to the free space", "[base][system]") {
  const ScratchDir scratch("system_budget");
  const std::filesystem::path& dir = scratch.path();
  const DiskBudget small = diskBudgetFor(dir, 1000);
  CHECK_FALSE(small.automatic);
  CHECK_FALSE(small.heldToFree);
  CHECK(small.bytes == 1000);
  CHECK(diskBudgetReason(small).empty());

  // far more than any disk has: the free space but a reserve, never less
  // than half of it, so the search stops before the disk is full
  const DiskBudget huge = diskBudgetFor(dir, 1000000 * kAutoDiskBudgetMax);
  REQUIRE(huge.free.has_value());
  CHECK(huge.heldToFree);
  CHECK(huge.bytes < *huge.free);
  CHECK(huge.bytes >= *huge.free / 2);
  CHECK(diskBudgetReason(huge).find("allows") != std::string::npos);
}

TEST_CASE("system: the memory budget is the one set, else 2 GB or with high half the memory",
          "[base][system]") {
  using sl::kSearchMemoryBytes;
  using sl::memoryBudget;
  using sl::memoryStates;
  CHECK(memoryBudget(0, false) == kSearchMemoryBytes);
  CHECK(memoryBudget(0, true) >= kSearchMemoryBytes);
  CHECK(memoryBudget(0, true) >= sl::physicalMemoryBytes() / 2);
  // set, high plays no part
  CHECK(memoryBudget(5 * kGB, false) == 5 * kGB);
  CHECK(memoryBudget(kGB, true) == kGB);
  CHECK(memoryStates(100, false, kGB) == kGB / 100);
  // never none
  CHECK(memoryStates(2 * kGB, false, kGB) == 1);
}

// What a saved search takes on the disk, for the list of changes since the
// save (changes since save, stage 4): a search made from another shares
// level files with it by hard links (decision 0055), and "412 GB" told
// twice over would be a number no disk shows.
TEST_CASE("system: the bytes below folders count a file once, however many names it has",
          "[base][system][changes]") {
  const ScratchDir scratch("system_folder_bytes");
  const std::filesystem::path full = scratch.path() / "slide-full";
  const std::filesystem::path window = scratch.path() / "slide-window";
  const std::filesystem::path away = scratch.path() / "nas" / "slide-window";
  std::filesystem::create_directories(full / "parts");
  std::filesystem::create_directories(window);
  std::filesystem::create_directories(away);
  writeBytes(full / "state.bin", 100);
  writeBytes(full / "000001.keys", 1000);
  writeBytes(full / "000002.keys", 1000);
  writeBytes(full / "parts" / "000003.keys", 30);
  writeBytes(window / "state.bin", 7);
  writeBytes(away / "000004.keys", 5000);
  // nothing there, no folders, an empty folder
  CHECK(sl::folderFileBytes({}) == 0);
  const std::array<std::filesystem::path, 1> none{scratch.path() / "not-there"};
  CHECK(sl::folderFileBytes(none) == 0);
  const std::array<std::filesystem::path, 1> one{full};
  // the folders below too
  CHECK(sl::folderFileBytes(one) == 2130);
  const std::array<std::filesystem::path, 3> all{full, window, away};
  CHECK(sl::folderFileBytes(all) == 7137);

  // the window search's levels are the full search's own files, under two
  // names of the same size as another file's: each counted once, in either
  // order, and alone where only one folder is asked
  std::error_code ec;
  std::filesystem::create_hard_link(full / "000001.keys", window / "000001.keys", ec);
  if (ec) {
    SKIP("no hard links in the temp folder: " << ec.message());
  }
  std::filesystem::create_hard_link(full / "000002.keys", window / "000002.keys", ec);
  REQUIRE_FALSE(ec);
  CHECK(sl::folderFileBytes(all) == 7137);
  const std::array<std::filesystem::path, 3> turned{away, window, full};
  CHECK(sl::folderFileBytes(turned) == 7137);
  const std::array<std::filesystem::path, 1> second{window};
  CHECK(sl::folderFileBytes(second) == 2007);
  // the first name deleted (the full search freed): the file is the window's alone
  std::filesystem::remove(full / "000001.keys");
  CHECK(sl::folderFileBytes(all) == 7137);
  CHECK(sl::folderFileBytes(one) == 1130);

  // a symbolic link is no file of the search's: neither it nor what it names
  std::filesystem::create_symlink(away / "000004.keys", window / "link.keys", ec);
  if (!ec) {
    CHECK(sl::folderFileBytes(second) == 2007);
    std::filesystem::create_directory_symlink(away, full / "linked-folder", ec);
    if (!ec) {
      CHECK(sl::folderFileBytes(one) == 1130);
    }
  }
}
