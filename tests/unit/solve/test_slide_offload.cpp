// SPDX-License-Identifier: GPL-3.0-or-later
// The offload folder of the slide search (decision 0050): the copy of one
// file and the thread that makes them; a search that moves its old levels
// there finds the path a search without finds; a paused one saves where
// each level is and is carried on, also with the folder gone for a while;
// a folder on the search's own disk, one not there, one that is full; the
// wait between two levels when the search's own disk is short; what is
// left over after a stop; the saved search deleted with its levels there.
#include "../scratch_dir.h"
#include "sliding_test_helpers.h"

#include "shapelogic/base/stop.h"
#include "shapelogic/solve/slide_offload.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

using namespace sl;
using namespace sl::sliding;
using namespace sl::test;

namespace {

// A file of `n` bytes that ends as a level file does (its signature).
void writeFile(const std::filesystem::path& p, std::size_t n) {
  std::ofstream out(p, std::ios::binary);
  std::string bytes(n, 'x');
  for (std::size_t i = 0; i < n; i++) {
    bytes[i] = static_cast<char>('a' + (i * 7) % 26);
  }
  out << bytes << "BTSLKEY3";
}

std::string readAll(const std::filesystem::path& p) {
  std::ifstream in(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// The names in a folder (none when it is not there).
std::vector<std::string> namesIn(const std::filesystem::path& dir) {
  std::vector<std::string> out;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    out.push_back(e.path().filename().string());
  }
  std::ranges::sort(out);
  return out;
}

// The one search folder in a work folder; empty when there is not one.
std::filesystem::path searchFolder(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> found;
  std::error_code ec;
  for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
    if (e.is_directory() && e.path().filename().string().starts_with("slide-")) {
      found.push_back(e.path());
    }
  }
  return found.size() == 1 ? found.front() : std::filesystem::path();
}

std::string stateMagicOf(const std::filesystem::path& folder) {
  std::ifstream in(folder / "state.bin", std::ios::binary);
  char magic[8] = {};
  in.read(magic, sizeof(magic));
  return in ? std::string(magic, sizeof(magic)) : std::string();
}

// A nested search from both ends whose levels go to the disk at once, in
// `work`, its old levels to `off` (empty: none), each level's copies done
// before the next level: what the cases look for (levels moved by a stop,
// by the end) must not depend on how fast the mover's thread runs beside
// the search's on a loaded machine.
SlideSearch onDisk(const std::filesystem::path& work, const std::filesystem::path& off) {
  SlideSearch s = nestedSearch(3);
  s.threads = 2;
  s.workDir = work.string();
  s.memoryLevelBytes = 1;
  s.autosaveFloorSeconds = 0;
  s.autosaveEveryLevel = true;
  if (!off.empty()) {
    s.offload.dir = off.string();
    s.offload.sameDiskOk = true;
    s.offload.pace = OffloadPace::EachLevel;
  }
  return s;
}

// Stopped `depth` moves deep, saved.
void stopAt(const GridBoard& g, SlideSearch& s, std::uint64_t depth) {
  StopSource stop;
  s.stop = stop.token();
  s.onDepth = [&](std::uint64_t at) {
    if (at >= depth) {
      stop.request(StopKind::Pause);
    }
  };
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, s).has_value());
  s.onDepth = nullptr;
  s.stop = StopToken();
  REQUIRE(s.outcome == SlideOutcome::Stopped);
  REQUIRE(s.saved);
}

}  // namespace

TEST_CASE("slide offload: a copy is whole and checked, and the mover makes them in turn",
          "[sliding][offload][parallel]") {
  const ScratchDir scratch("slideoffcopy");
  const std::filesystem::path from = scratch.path() / "000007.keys";
  const std::filesystem::path off = scratch.path() / "off";
  std::filesystem::create_directories(off);
  writeFile(from, 3000000);
  const std::atomic<bool> go{false};

  const Result<std::uint64_t> copied = sliding::detail::offloadCopy(from, off / "000007.keys", 0, go);
  REQUIRE(copied.has_value());
  CHECK(*copied == std::filesystem::file_size(from));
  CHECK(readAll(off / "000007.keys") == readAll(from));
  CHECK(namesIn(off) == std::vector<std::string>{"000007.keys"});

  // held to a rate: 3 MB at 20 MB/s takes 0.15 s at least
  const auto began = std::chrono::steady_clock::now();
  REQUIRE(sliding::detail::offloadCopy(from, off / "000008.keys", 20000000, go).has_value());
  CHECK(std::chrono::steady_clock::now() - began >= std::chrono::milliseconds(140));

  // stopped: nothing left of it
  const std::atomic<bool> stopped{true};
  const Result<std::uint64_t> no = sliding::detail::offloadCopy(from, off / "000009.keys", 0, stopped);
  REQUIRE_FALSE(no.has_value());
  CHECK(no.error().code == Errc::InvalidState);
  // a file that is not there, and a folder that is not there: why, nothing left
  const Result<std::uint64_t> gone =
      sliding::detail::offloadCopy(scratch.path() / "nothing.keys", off / "000010.keys", 0, go);
  REQUIRE_FALSE(gone.has_value());
  CHECK(gone.error().code == Errc::IoError);
  const Result<std::uint64_t> nowhere =
      sliding::detail::offloadCopy(from, scratch.path() / "absent" / "000011.keys", 0, go);
  REQUIRE_FALSE(nowhere.has_value());
  CHECK(nowhere.error().message.find("could not be written") != std::string::npos);
  CHECK(namesIn(off) == std::vector<std::string>{"000007.keys", "000008.keys"});

  CHECK(sliding::detail::isOffloadName("000123.keys"));
  CHECK(sliding::detail::isOffloadName("000123.keys.partial"));
  CHECK_FALSE(sliding::detail::isOffloadName("state.bin"));
  CHECK_FALSE(sliding::detail::isOffloadName(".keys"));
  CHECK_FALSE(sliding::detail::isOffloadName("notes.keys.txt"));
  CHECK_FALSE(sliding::detail::isOffloadName("a1.keys"));

  // the mover: the jobs in turn, each told once, one that fails with why
  sliding::detail::OffloadMover mover(0);
  StopToken none;
  CHECK_FALSE(mover.waitDone(none));
  mover.add({1, from, off / "000020.keys", 3000008});
  mover.add({2, scratch.path() / "missing.keys", off / "000021.keys", 5});
  mover.add({3, from, off / "000022.keys", 3000008});
  std::vector<sliding::detail::OffloadMover::Done> done;
  while (done.size() < 3) {
    REQUIRE(mover.waitDone(none));
    for (sliding::detail::OffloadMover::Done& d : mover.take()) {
      done.push_back(d);
    }
  }
  REQUIRE(done.size() == 3);
  CHECK(done[0].id == 1);
  CHECK(done[0].error.empty());
  CHECK(done[1].id == 2);
  CHECK_FALSE(done[1].error.empty());
  CHECK(done[2].id == 3);
  CHECK(mover.pending() == 0);
  CHECK(mover.pendingBytes() == 0);
  CHECK(readAll(off / "000022.keys") == readAll(from));

  // canceled: the copy under way stops, its partial file goes, nothing is told
  sliding::detail::OffloadMover slow(1000000);
  slow.add({4, from, off / "000030.keys", 3000008});
  slow.add({5, from, off / "000031.keys", 3000008});
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  slow.cancel();
  CHECK(slow.take().empty());
  CHECK(slow.pending() == 0);
  CHECK_FALSE(std::filesystem::exists(off / "000030.keys.partial"));
  CHECK_FALSE(std::filesystem::exists(off / "000030.keys"));
  CHECK_FALSE(std::filesystem::exists(off / "000031.keys"));

  // made to copy only while waited for: nothing begun until then, then done
  sliding::detail::OffloadMover held(0, true);
  held.add({6, from, off / "000040.keys", 3000008});
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK_FALSE(std::filesystem::exists(off / "000040.keys"));
  CHECK_FALSE(std::filesystem::exists(off / "000040.keys.partial"));
  CHECK(held.pending() == 1);
  REQUIRE(held.waitDone(none));
  const std::vector<sliding::detail::OffloadMover::Done> heldDone = held.take();
  REQUIRE(heldDone.size() == 1);
  CHECK(heldDone[0].error.empty());
  CHECK(readAll(off / "000040.keys") == readAll(from));
}

TEST_CASE("slide offload: the state names each level where it is", "[sliding][offload]") {
  const ScratchDir scratch("slideoffstate");
  const std::filesystem::path dir = scratch.path() / "slide-0123456789abcdef";
  std::filesystem::create_directories(dir);
  const std::filesystem::path off =
      std::filesystem::absolute(scratch.path() / "nas" / "slide-0123456789abcdef");
  sliding::detail::SavedSearch st;
  st.problemKey = 7;
  st.searchKey = 8;
  st.visited = 100;
  st.fileNumber = 20;
  st.nested = true;
  st.bidirectional = true;
  st.side[0] = {5, "000010.keys", "000011.keys", {{1, "000001.keys"}, {2, "000002.keys"}}, {}};
  st.side[1] = {4, "000012.keys", "000013.keys", {{1, "000003.keys"}}, {}};
  st.visitedSets = {"000014.keys"};
  st.goalVisitedSets = {"000015.keys"};
  // none moved: written as ever
  REQUIRE(sliding::detail::writeState(dir, st));
  CHECK(stateMagicOf(dir) == "BTSLSV02");
  sliding::detail::SavedSearch back;
  REQUIRE(sliding::detail::readState(dir, back, true));
  CHECK(back.offloadDirs.empty());
  CHECK(sliding::detail::storedPath(dir, back, 0, 1) == dir / "000002.keys");

  st.offloadDirs = {off.string()};
  st.side[0].storedAt = {1, 0};
  st.side[1].storedAt = {1};
  REQUIRE(sliding::detail::writeState(dir, st));
  CHECK(stateMagicOf(dir) == "BTSLSV05");
  REQUIRE(sliding::detail::readState(dir, back, true));
  CHECK(back.offloadDirs == st.offloadDirs);
  CHECK(back.side[0].storedAt == std::vector<std::uint32_t>{1, 0});
  CHECK(back.side[1].storedAt == std::vector<std::uint32_t>{1});
  CHECK(back.visitedSets == st.visitedSets);
  CHECK(back.goalVisitedSets == st.goalVisitedSets);
  CHECK(sliding::detail::storedPath(dir, back, 0, 0) == off / "000001.keys");
  CHECK(sliding::detail::storedPath(dir, back, 0, 1) == dir / "000002.keys");
  CHECK(sliding::detail::storedPath(dir, back, 1, 0) == off / "000003.keys");
  CHECK(sliding::detail::savedText(back).find("1=000001.keys@1") != std::string::npos);
  CHECK(sliding::detail::savedText(back).find("offload folders 1=" + off.string()) != std::string::npos);
  // the keys alone, as a saved search's owner is told
  sliding::detail::SavedSearch keys;
  REQUIRE(sliding::detail::readState(dir, keys, false));
  CHECK(keys.searchKey == 8);

  // from the start alone (BTSLSV01's fields)
  st.bidirectional = false;
  st.goalVisitedSets.clear();
  REQUIRE(sliding::detail::writeState(dir, st));
  sliding::detail::SavedSearch alone;
  REQUIRE(sliding::detail::readState(dir, alone, true));
  CHECK(alone.offloadDirs == st.offloadDirs);
  CHECK(alone.visitedSets == st.visitedSets);
  CHECK(alone.goalVisitedSets.empty());

  // a folder not of the search's own name, or not absolute, is a damaged state
  st.offloadDirs = {(scratch.path() / "nas" / "other").string()};
  REQUIRE(sliding::detail::writeState(dir, st));
  CHECK_FALSE(sliding::detail::readState(dir, back, true));
  st.offloadDirs = {"slide-0123456789abcdef"};
  REQUIRE(sliding::detail::writeState(dir, st));
  CHECK_FALSE(sliding::detail::readState(dir, back, true));

  // deleted with its folders there; nothing else there goes
  st.offloadDirs = {off.string()};
  REQUIRE(sliding::detail::writeState(dir, st));
  std::filesystem::create_directories(off);
  writeFile(off / "000001.keys", 10);
  writeFile(scratch.path() / "nas" / "keep.txt", 10);
  sliding::detail::removeSearchFolder(dir);
  CHECK_FALSE(std::filesystem::exists(dir));
  CHECK_FALSE(std::filesystem::exists(off));
  CHECK(std::filesystem::exists(scratch.path() / "nas" / "keep.txt"));
}

TEST_CASE("slide offload: a search moves its old levels and finds the path it finds without",
          "[sliding][offload][parallel][slow]") {
  const ScratchDir scratch("slideoffpath");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;

  SlideSearch plain = onDisk(work, {});
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());
  REQUIRE(fromGoal);
  REQUIRE(whole->getMoves() >= 14);
  CHECK(plain.offloadedFiles == 0);

  SlideSearch moved = onDisk(work, off);
  std::vector<std::string> told;
  moved.onLog = [&](LogLevel, const std::string& text) { told.push_back(text); };
  const std::optional<Separation> path = searched(g, moved, fromGoal);
  REQUIRE(path.has_value());
  CHECK(placesAlong(*path) == placesAlong(*whole));
  CHECK(moved.visited == plain.visited);
  CHECK(moved.offloadedFiles > 0);
  CHECK(moved.offloadedBytes > 0);
  CHECK(moved.offloadStoppedWhy.empty());
  // the levels it keeps less those the search held on its own disk
  CHECK(moved.diskBytes <= plain.diskBytes);
  // the trace said where it read them
  CHECK(std::ranges::any_of(told, [](const std::string& t) {
    return t.starts_with("The path is traced back through ");
  }));
  // both folders go with the search
  CHECK(namesIn(work).empty());
  CHECK(namesIn(off).empty());

  // a search from the start alone, its levels only kept for tracing back
  const SlideFixture k = slideFixture(4, 5, kKlotski);
  SlideSearch klotski;
  klotski.threads = 2;
  klotski.workDir = work.string();
  klotski.memoryLevelBytes = 1;
  const std::optional<Separation> straight = findSlidePath(k.puz, k.pr(), *k.start, klotski);
  REQUIRE(straight.has_value());
  SlideSearch klotskiOff = klotski;
  klotskiOff.offload.dir = off.string();
  klotskiOff.offload.sameDiskOk = true;
  const std::optional<Separation> again = findSlidePath(k.puz, k.pr(), *k.start, klotskiOff);
  REQUIRE(again.has_value());
  CHECK(placesAlong(*again) == placesAlong(*straight));
  CHECK(klotskiOff.offloadedFiles > 0);
  CHECK(namesIn(work).empty());
  CHECK(namesIn(off).empty());

  // a window of levels keeps nothing old: nothing goes
  SlideSearch window = onDisk(work, off);
  window.window = 3;
  REQUIRE(searched(g, window, fromGoal).has_value());
  CHECK(window.offloadedFiles == 0);
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: a paused search names its moved levels and is carried on",
          "[sliding][offload][resume][parallel][slow]") {
  const ScratchDir scratch("slideoffresume");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch plain = onDisk(work, {});
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());
  const unsigned int moves = whole->getMoves();

  for (const bool offloadOnSecond : {true, false}) {
    INFO("the second run with the offload folder: " << offloadOnSecond);
    SlideSearch first = onDisk(work, off);
    stopAt(g, first, moves - 2);
    REQUIRE(first.offloadedFiles > 0);
    const std::filesystem::path main = searchFolder(work);
    REQUIRE_FALSE(main.empty());
    const std::filesystem::path there = off / main.filename();
    CHECK(stateMagicOf(main) == "BTSLSV05");
    // each moved level in one folder only
    const std::vector<std::string> moved = namesIn(there);
    REQUIRE_FALSE(moved.empty());
    for (const std::string& name : moved) {
      CHECK(sliding::detail::isOffloadName(name));
      CHECK_FALSE(name.ends_with(".partial"));
      CHECK_FALSE(std::filesystem::exists(main / name));
    }
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(main, st, true));
    REQUIRE(st.offloadDirs.size() == 1);
    CHECK(std::filesystem::equivalent(st.offloadDirs[0], there));

    SlideSearch second = onDisk(work, offloadOnSecond ? off : std::filesystem::path());
    const std::optional<Separation> path = searched(g, second, fromGoal);
    REQUIRE(path.has_value());
    CHECK(second.resumed);
    CHECK(placesAlong(*path) == placesAlong(*whole));
    CHECK(second.visited == plain.visited);
    CHECK(namesIn(work).empty());
    CHECK(namesIn(off).empty());
  }

  // stopped, carried on to another stop, and on to the path: the levels
  // moved in each run named where they are
  SlideSearch a = onDisk(work, off);
  stopAt(g, a, moves / 2 + 1);
  SlideSearch b = onDisk(work, off);
  stopAt(g, b, moves - 1);
  CHECK(b.resumed);
  SlideSearch c = onDisk(work, off);
  const std::optional<Separation> last = searched(g, c, fromGoal);
  REQUIRE(last.has_value());
  CHECK(placesAlong(*last) == placesAlong(*whole));
  CHECK(namesIn(off).empty());

  // thrown away with the problem's saved searches, its levels there too
  SlideSearch d = onDisk(work, off);
  stopAt(g, d, moves - 2);
  REQUIRE_FALSE(namesIn(off).empty());
  discardSaved(g.puz, g.pr(), work.string());
  CHECK(namesIn(work).empty());
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: with the offload folder gone the saved search is kept until it is back",
          "[sliding][offload][resume][parallel]") {
  const ScratchDir scratch("slideoffgone");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  const std::filesystem::path away = scratch.path() / "unplugged";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch plain = onDisk(work, {});
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());

  SlideSearch first = onDisk(work, off);
  stopAt(g, first, whole->getMoves() - 2);
  const std::filesystem::path main = searchFolder(work);
  const std::vector<std::string> before = namesIn(main);
  const std::vector<std::string> there = namesIn(off / main.filename());
  REQUIRE_FALSE(there.empty());

  // the share unplugged: nothing searched, nothing deleted, why told
  std::filesystem::rename(off, away);
  for (int tries = 0; tries < 2; tries++) {
    SlideSearch second = onDisk(work, off);
    CHECK_FALSE(searched(g, second, fromGoal).has_value());
    CHECK(second.outcome == SlideOutcome::Disk);
    CHECK(second.savedUnread);
    CHECK(second.error.find("moved to the offload folder") != std::string::npos);
    CHECK(second.error.find("not connected") != std::string::npos);
    // moving nothing meanwhile (the folder is not there)
    CHECK(second.offloadStoppedWhy.find("is not there") != std::string::npos);
    CHECK(namesIn(main) == before);
    CHECK(namesIn(away / main.filename()) == there);
  }
  // back: carried on to the path
  std::filesystem::rename(away, off);
  SlideSearch third = onDisk(work, off);
  const std::optional<Separation> path = searched(g, third, fromGoal);
  REQUIRE(path.has_value());
  CHECK(third.resumed);
  CHECK(placesAlong(*path) == placesAlong(*whole));
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: a folder on the search's own disk, not there or full moves nothing more",
          "[sliding][offload][parallel][slow]") {
  const ScratchDir scratch("slideoffnot");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch plain = onDisk(work, {});
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());

  // on the disk of the work folder (the tests' scratch folder): as without one
  SlideSearch same = onDisk(work, off);
  same.offload.sameDiskOk = false;
  std::vector<std::string> told;
  same.onLog = [&](LogLevel, const std::string& text) { told.push_back(text); };
  stopAt(g, same, whole->getMoves() - 2);
  CHECK(same.offloadedFiles == 0);
  CHECK(same.offloadStoppedWhy.find("is on the disk of the search's folder") != std::string::npos);
  CHECK(std::ranges::count_if(told, [](const std::string& t) {
          return t.starts_with("No levels are moved to the offload folder: ");
        }) == 1);
  CHECK(stateMagicOf(searchFolder(work)) == "BTSLSV02");
  CHECK(namesIn(off).empty());
  discardSaved(g.puz, g.pr(), work.string());

  // not there: never made
  SlideSearch missing = onDisk(work, scratch.path() / "no-such-share");
  REQUIRE(searched(g, missing, fromGoal).has_value());
  CHECK(missing.offloadedFiles == 0);
  CHECK(missing.offloadStoppedWhy.find("is not there") != std::string::npos);
  CHECK_FALSE(std::filesystem::exists(scratch.path() / "no-such-share"));

  // full after a few levels: the rest stay, the same path
  SlideSearch full = onDisk(work, off);
  full.offload.maxBytes = 1;
  REQUIRE(searched(g, full, fromGoal).has_value());
  CHECK(full.offloadedFiles == 0);
  SlideSearch some = onDisk(work, off);
  stopAt(g, some, whole->getMoves() - 2);
  const std::uint64_t all = some.offloadedBytes;
  discardSaved(g.puz, g.pr(), work.string());
  SlideSearch part = onDisk(work, off);
  part.offload.maxBytes = all / 2;
  const std::optional<Separation> path = searched(g, part, fromGoal);
  REQUIRE(path.has_value());
  CHECK(placesAlong(*path) == placesAlong(*whole));
  CHECK(part.offloadedFiles > 0);
  CHECK(part.offloadedBytes <= all / 2);
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: copies cut short and copies no save names go when carried on",
          "[sliding][offload][resume]") {
  const ScratchDir scratch("slideoffleft");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch plain = onDisk(work, {});
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());

  SlideSearch first = onDisk(work, off);
  stopAt(g, first, whole->getMoves() - 2);
  const std::filesystem::path there = off / searchFolder(work).filename();
  writeFile(there / "999990.keys.partial", 100);
  writeFile(there / "999991.keys", 100);
  writeFile(there / "notes.txt", 100);
  SlideSearch second = onDisk(work, off);
  stopAt(g, second, whole->getMoves() - 1);
  CHECK(second.resumed);
  // what the search does not write there is not the search's to delete
  const std::vector<std::string> left = namesIn(there);
  CHECK(std::ranges::find(left, "notes.txt") != left.end());
  CHECK(std::ranges::find(left, "999990.keys.partial") == left.end());
  CHECK(std::ranges::find(left, "999991.keys") == left.end());
  // (the search's folder there goes with the search, as its own folder does)
  SlideSearch third = onDisk(work, off);
  const std::optional<Separation> path = searched(g, third, fromGoal);
  REQUIRE(path.has_value());
  CHECK(placesAlong(*path) == placesAlong(*whole));
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: the search waits for the moves when its own disk is short",
          "[sliding][offload][parallel]") {
  const ScratchDir scratch("slideoffwait");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch plain = onDisk(work, {});
  plain.measureLevelBytes = 1;
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());
  REQUIRE(plain.diskBytes > 0);

  // a disk of `fraction` of what the search took at its most, with the
  // moves held to `rate`, each begun only while the search waits for them:
  // a mover slower than the levels however loaded the machine is (free,
  // the copies of a slow level may all be done before the next needs the
  // room, and nothing is waited for)
  std::vector<std::string> told;
  auto onSmallDisk = [&](double fraction, std::uint64_t rate, bool offload) {
    SlideSearch s = onDisk(work, offload ? off : std::filesystem::path());
    s.measureLevelBytes = 1;
    s.diskReserve = 0;
    s.pretendDiskBytes = static_cast<std::uint64_t>(static_cast<double>(plain.diskBytes) * fraction);
    s.offload.bytesPerSecond = rate;
    s.offload.pace = OffloadPace::WhenWaited;
    told.clear();
    s.onLog = [&](LogLevel, const std::string& text) { told.push_back(text); };
    (void)searched(g, s, fromGoal);
    s.onLog = nullptr;
    discardSaved(g.puz, g.pr(), work.string());
    return s;
  };
  const auto waitTold = [&]() {
    return std::ranges::any_of(told, [](const std::string& t) {
      return t.starts_with("The search's disk is short of room: it waits for its older levels");
    });
  };
  // On a disk the search without moves stops on, short of room for its
  // next level, the search with them waits for them between two levels and
  // goes deeper (its visited sets, which stay, fill the disk in the end).
  // Held to 10 kB/s, a copy of one of these levels (a hundred bytes or so)
  // takes a millisecond at least, and the first wait holds a whole copy.
  bool shown = false;
  for (int tenths = 9; tenths >= 5 && !shown; tenths--) {
    const double fraction = tenths / 10.0;
    const SlideSearch without = onSmallDisk(fraction, 0, false);
    if (without.outcome != SlideOutcome::Disk) {
      continue;
    }
    CHECK(without.offloadWaitMs == 0);
    CHECK_FALSE(waitTold());
    const SlideSearch with = onSmallDisk(fraction, 10000, true);
    INFO("a disk of " << fraction << " of the search's most");
    if (with.depth > without.depth) {
      // the stop told the kept levels the offload folder could take (decision 0054)
      REQUIRE(without.diskStop.has_value());
      CHECK(without.diskStop->movableBytes > 0);
      CHECK(with.offloadedFiles > 0);
      CHECK(waitTold());
      CHECK(with.offloadWaitMs > 0);
      CHECK((with.outcome == SlideOutcome::Found || with.outcome == SlideOutcome::Disk));
      shown = true;
    }
  }
  CHECK(shown);
  CHECK(namesIn(off).empty());
}

// ---- A window of levels on a full disk (decision 0054) ----

namespace {

// A search from both ends with a window of 3 levels and nested slides, its
// levels on the disk at once in `work`, the offload folder `off` (empty:
// none) used when the disk is full with `whenFull`, ending where its two
// ends meet.
SlideSearch windowOnDisk(const std::filesystem::path& work, const std::filesystem::path& off,
                         bool whenFull) {
  SlideSearch s = onDisk(work, off);
  s.window = 3;
  s.meetingOnly = true;
  s.measureLevelBytes = 1;
  s.offload.whenFull = whenFull;
  // the copies beside the levels, as in a solve: a window search waits for
  // what the room lacks, whatever the mover's pace
  s.offload.pace = OffloadPace::Free;
  return s;
}

// Searched on a disk of `bytes` (all it holds is the search's), told
// where its levels went.
SlideSearch onDiskOf(const GridBoard& g, SlideSearch s, std::uint64_t bytes) {
  s.diskReserve = 0;
  s.pretendDiskBytes = bytes;
  bool fromGoal = false;
  (void)searched(g, s, fromGoal);
  return s;
}

// The largest disk, in tenths of `most` (the most the search's files took
// on a disk without a limit) up to twice that, on which a window search
// without the offload folder stops for the disk (its need for the next
// level is told with a margin); 0 when none is.
std::uint64_t smallDisk(const GridBoard& g, const std::filesystem::path& work, std::uint64_t most) {
  for (int tenths = 20; tenths >= 3; tenths--) {
    const auto bytes = static_cast<std::uint64_t>(static_cast<double>(most) * tenths / 10.0);
    const SlideSearch without = onDiskOf(g, windowOnDisk(work, {}, false), bytes);
    discardSaved(g.puz, g.pr(), work.string());
    if (without.outcome == SlideOutcome::Disk && without.saved) {
      return bytes;
    }
  }
  return 0;
}

}  // namespace

TEST_CASE("slide offload: a level in the offload folder is read where it is, in large pieces",
          "[sliding][offload][window]") {
  const ScratchDir scratch("slideoffread");
  using Set = levels::KeySet<std::uint64_t>;
  const std::filesystem::path here = scratch.path() / "000001.keys";
  std::filesystem::create_directories(scratch.path() / "nas");
  const std::filesystem::path there = scratch.path() / "nas" / "000001.keys";
  Set set;
  REQUIRE(set.create(here, levels::FileOptions{9, levels::kLookupChunkBytes, nullptr}));
  std::vector<std::uint64_t> keys;
  for (std::uint64_t k = 0; k < 200000; k++) {
    keys.push_back(k * 7 + (k % 5));
    REQUIRE(set.add(keys.back()));
  }
  REQUIRE(set.finish());
  REQUIRE(sliding::detail::offloadCopy(here, there, 0, std::atomic<bool>{false}).has_value());

  // moved with its index kept: read there, the same keys; the file it was
  // in no longer read
  set.relocate(there, true);
  REQUIRE(set.indexed());
  std::filesystem::remove(here);
  set.setReadAhead(sliding::detail::kOffloadReadAhead);
  std::vector<std::uint64_t> back;
  REQUIRE(set.load(back));
  CHECK(back == keys);
  std::vector<std::uint64_t> look = {keys[5], keys[5] + 1, keys[150000], keys.back() + 1};
  std::vector<char> found(look.size(), 0);
  Set::Reader reader(set, std::size_t{1} << 12);
  REQUIRE(set.find(look.data(), look.size(), found.data(), reader));
  CHECK(found == std::vector<char>{1, 0, 1, 0});

  // paced as over a network: a whole read of it at 20 MB/s takes its time,
  // and every read a round trip more
  const levels::ReadThrottle link(20000000, 0);
  set.setThrottle(&link);
  set.release();
  auto began = std::chrono::steady_clock::now();
  REQUIRE(set.load(back));
  const double seconds = static_cast<double>(std::filesystem::file_size(there)) / 20e6;
  CHECK(std::chrono::steady_clock::now() - began >=
        std::chrono::duration<double>(seconds * 0.9));
  const levels::ReadThrottle slow(0, 30);
  set.setThrottle(&slow);
  began = std::chrono::steady_clock::now();
  REQUIRE(set.load(back));
  CHECK(std::chrono::steady_clock::now() - began >= std::chrono::milliseconds(25));
  CHECK(back == keys);
  set.setThrottle(nullptr);

  // the mover deletes files there on its own thread, before its copies
  sliding::detail::OffloadMover mover(0);
  mover.remove(there);
  mover.drainRemoves();
  CHECK_FALSE(std::filesystem::exists(there));
  set.keepFile();
}

TEST_CASE("slide offload: a window search on a full disk moves its older levels and meets as it would",
          "[sliding][offload][window][parallel]") {
  const ScratchDir scratch("slideoffwindow");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);

  SlideSearch plain = windowOnDisk(work, {}, false);
  bool fromGoal = false;
  (void)searched(g, plain, fromGoal);
  REQUIRE(plain.outcome == SlideOutcome::Met);
  REQUIRE(plain.meeting.has_value());
  REQUIRE(plain.diskBytes > 0);

  // a disk the search without the offload folder stops on, saved
  const std::uint64_t bytes = smallDisk(g, work, plain.diskBytes);
  REQUIRE(bytes > 0);
  const SlideSearch without = onDiskOf(g, windowOnDisk(work, off, false), bytes);
  CHECK(without.outcome == SlideOutcome::Disk);
  CHECK(without.offloadedFiles == 0);
  // why, with the sizes, and that the offload folder would let it go on
  REQUIRE(without.diskStop.has_value());
  INFO("need " << without.diskStop->needBytes << ", free " << without.diskStop->freeBytes
               << ", movable " << without.diskStop->movableBytes);
  CHECK_FALSE(without.diskStop->byLimit);
  CHECK(without.diskStop->needBytes > without.diskStop->freeBytes);
  CHECK(without.diskStop->movableBytes > 0);
  CHECK(without.diskStop->offloadHelps);
  CHECK(without.error.find("The disk is nearly full: the search's next move needs about ") == 0);
  CHECK(namesIn(off).empty());
  discardSaved(g.puz, g.pr(), work.string());

  // with it the search goes on to the same meeting, level for level
  SlideSearch with = windowOnDisk(work, off, true);
  std::vector<std::string> told;
  with.onLog = [&](LogLevel, const std::string& text) { told.push_back(text); };
  with = onDiskOf(g, with, bytes);
  REQUIRE(with.outcome == SlideOutcome::Met);
  REQUIRE(with.meeting.has_value());
  CHECK(with.meeting->fromStart == plain.meeting->fromStart);
  CHECK(with.meeting->fromGoal == plain.meeting->fromGoal);
  CHECK(with.visited == plain.visited);
  CHECK(with.offloadedFiles > 0);
  CHECK(with.offloadStoppedWhy.empty());
  CHECK(with.diskBytes <= bytes);
  CHECK(std::ranges::any_of(told, [](const std::string& t) {
    return t.starts_with("When the search's disk has no room for the next level, the window's");
  }));
  // nothing left behind there
  CHECK(namesIn(off).empty());
  CHECK(namesIn(work).empty());

  // and the whole path, its halves searched as ever
  SlideSearch path = windowOnDisk(work, off, true);
  path.meetingOnly = false;
  SlideSearch whole = windowOnDisk(work, {}, false);
  whole.meetingOnly = false;
  const std::optional<Separation> a = searched(g, whole, fromGoal);
  REQUIRE(a.has_value());
  path.diskReserve = 0;
  path.pretendDiskBytes = bytes;
  const std::optional<Separation> b = searched(g, path, fromGoal);
  REQUIRE(b.has_value());
  CHECK(placesAlong(*b) == placesAlong(*a));
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: a window search paused with levels moved names them and is carried on",
          "[sliding][offload][window][resume][parallel]") {
  const ScratchDir scratch("slideoffwinresume");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  const std::filesystem::path unplugged = scratch.path() / "unplugged";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  SlideSearch plain = windowOnDisk(work, {}, false);
  bool fromGoal = false;
  (void)searched(g, plain, fromGoal);
  REQUIRE(plain.outcome == SlideOutcome::Met);
  const unsigned int moves = plain.meeting->fromStart + plain.meeting->fromGoal;
  const std::uint64_t bytes = smallDisk(g, work, plain.diskBytes);
  REQUIRE(bytes > 0);

  // paused a move before the meeting, levels moved: named where they are,
  // never an end's newest
  const auto paused = [&]() {
    SlideSearch first = windowOnDisk(work, off, true);
    first.diskReserve = 0;
    first.pretendDiskBytes = bytes;
    first.maxDepth = moves - 1;
    (void)searched(g, first, fromGoal);
    REQUIRE(first.outcome == SlideOutcome::Stopped);
    REQUIRE(first.saved);
    REQUIRE(first.offloadedFiles > 0);
    const std::filesystem::path main = searchFolder(work);
    REQUIRE_FALSE(main.empty());
    sliding::detail::SavedSearch st;
    REQUIRE(sliding::detail::readState(main, st, true));
    const bool moved = std::ranges::any_of(st.side, [](const sliding::detail::SavedSide& s) {
      return s.prevAt != 0 || std::ranges::any_of(s.storedAt, [](std::uint32_t at) { return at != 0; });
    });
    if (moved) {
      CHECK(stateMagicOf(main) == "BTSLSV07");
      REQUIRE(st.offloadDirs.size() == 1);
      CHECK(std::filesystem::equivalent(st.offloadDirs[0], off / main.filename()));
    } else {
      CHECK(stateMagicOf(main) == "BTSLSV03");
    }
    for (const sliding::detail::SavedSide& s : st.side) {
      CHECK(s.curAt == 0);
    }
    return moved;
  };

  for (const bool setting : {true, false}) {
    INFO("carried on with the offload folder set: " << setting);
    REQUIRE(paused());
    // carried on, with or without the setting: the levels are read there
    SlideSearch second = windowOnDisk(work, setting ? off : std::filesystem::path(), setting);
    (void)searched(g, second, fromGoal);
    CHECK(second.resumed);
    REQUIRE(second.outcome == SlideOutcome::Met);
    CHECK(second.meeting->fromStart + second.meeting->fromGoal == moves);
    CHECK(second.visited == plain.visited);
    CHECK(namesIn(work).empty());
    CHECK(namesIn(off).empty());
  }

  // the offload folder unplugged: kept, nothing searched; once back, carried on
  REQUIRE(paused());
  const std::filesystem::path main = searchFolder(work);
  const std::vector<std::string> before = namesIn(main);
  std::filesystem::rename(off, unplugged);
  SlideSearch gone = windowOnDisk(work, off, true);
  (void)searched(g, gone, fromGoal);
  CHECK(gone.outcome == SlideOutcome::Disk);
  CHECK(gone.savedUnread);
  CHECK(gone.error.find("moved to the offload folder") != std::string::npos);
  CHECK(namesIn(main) == before);
  std::filesystem::rename(unplugged, off);
  SlideSearch back = windowOnDisk(work, off, true);
  (void)searched(g, back, fromGoal);
  CHECK(back.resumed);
  REQUIRE(back.outcome == SlideOutcome::Met);
  CHECK(back.visited == plain.visited);
  CHECK(namesIn(off).empty());
}

TEST_CASE("slide offload: a window made from a full search with moved levels carries it on",
          "[sliding][offload][window][resume][parallel]") {
  const ScratchDir scratch("slideoffwinfrom");
  const std::filesystem::path work = scratch.path() / "work";
  const std::filesystem::path off = scratch.path() / "nas";
  std::filesystem::create_directories(off);
  const GridBoard g = settledBoard(37);
  bool fromGoal = false;
  SlideSearch plain = onDisk(work, {});
  const std::optional<Separation> whole = searched(g, plain, fromGoal);
  REQUIRE(whole.has_value());

  for (const unsigned int window : {3U, 6U}) {
    INFO("a window of " << window);
    SlideSearch full = onDisk(work, off);
    stopAt(g, full, whole->getMoves() - 2);
    REQUIRE(full.offloadedFiles > 0);
    REQUIRE(stateMagicOf(searchFolder(work)) == "BTSLSV05");
    SlideSearch carried = onDisk(work, off);
    carried.window = window;
    carried.windowFromSaved = true;
    // (the saved search kept, to be looked at after: SlideSettings::keepSaved)
    carried.keepSaved = true;
    carried.offload.whenFull = true;
    const std::optional<Separation> path = searched(g, carried, fromGoal);
    REQUIRE(path.has_value());
    CHECK_FALSE(carried.convertedFrom.empty());
    CHECK(path->getMoves() == whole->getMoves());
    discardSaved(g.puz, g.pr(), work.string());
    CHECK(namesIn(off).empty());
  }
}
