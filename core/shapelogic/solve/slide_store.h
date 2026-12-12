// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The slide search's sets and saved searches (internal to the slide
/// search, cleanup item 21.1): the search's folder and its name, SetStore
/// (every level, run and merged set, in memory or in a file), the merges
/// and RunBuilder; the state file, which slide_saved.cpp reads and writes.

#include "shapelogic/base/error.h"
#include "shapelogic/base/memory_share.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/solve/slide_board.h"
#include "shapelogic/solve/slide_levels.h"
#include "shapelogic/solve/sliding_search.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sl {
class Problem;
class Puzzle;
}  // namespace sl

namespace sl::sliding::detail {

// Runs f(i) for every i in [0, n) on up to `threads` threads of the pool,
// each index once (the original's onThreads gave each index a thread of
// its own; the pool may lend fewer).
template <class F>
void forEachIndex(ThreadPool& pool, unsigned int threads, std::size_t n, F f) {
  std::atomic<std::size_t> next{0};
  pool.run(std::max(1U, std::min<unsigned int>(threads, static_cast<unsigned int>(n))),
           [&](unsigned int) {
             for (std::size_t i = next.fetch_add(1); i < n; i = next.fetch_add(1)) {
               f(i);
             }
           });
}

// Gives memory freed by a search level back to the system: the allocator
// keeps large blocks for reuse otherwise, and a level is large.
void releaseFreeMemory();

// Names a problem's saved searches: the problem's uid, the tray with its
// start and goal marks, and the pieces with their counts. Nothing of the
// start layout, so that the searches of every start of the problem are
// found together. The uid (decision 0044) keeps apart the searches of two
// problems alike in every cell; a problem without one (paused by a version
// before uids) is named as those versions named it.
std::uint64_t problemKeyOf(const Puzzle& puzzle, const Problem& problem);

// A saved search's folder in the work folder, by the search's name
// (nameSpace).
std::string folderName(std::uint64_t key);

// Deletes the saved search in `dir` (with what it holds), and its folders
// in offload folders that its state names (decision 0050): a saved
// search's folder is deleted nowhere else. Its state.bin is renamed first
// (kStateDeleting) and the folder synced, so that the folder holds no saved
// search from that moment, whatever is left of it when the deletion is cut
// short (the program killed): never a state that names files that are gone.
// The renamed state goes last, once everything else is gone: a deletion
// carried on (this function again) finds the folders in offload folders by
// it.
//
// A state.bin that is there and cannot be renamed: what throws a search
// away for good (discardSaved, SearchFolder::wipe, a search's own folder at
// its end) deletes all the same, whatever can go. With `onlyRenamed`, for a
// saved search that must stay one until its deletion has begun in that one
// stroke (freeSavedSource), nothing is deleted then, and false returned:
// the folder is as it was.
bool removeSearchFolder(const std::filesystem::path& dir, bool onlyRenamed = false);

// What a saved search's state.bin is called while the search is deleted
// (removeSearchFolder): no search takes it for a state.
inline constexpr std::string_view kStateDeleting = "state.deleting";

// The folder of one search's files in the work folder, named after the
// search so that a saved search is found again: made the first time it is
// needed, removed with everything in it when the search ends unless the
// search is saved there (keep). With no work folder there is none.
class SearchFolder {
 public:
  SearchFolder(const std::string& workDir, std::uint64_t key) {
    if (!workDir.empty()) {
      base_ = workDir;
      name_ = folderName(key);
    }
  }
  ~SearchFolder() {
    if (!dir.empty() && !keep) {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  }
  SearchFolder(const SearchFolder&) = delete;
  SearchFolder& operator=(const SearchFolder&) = delete;

  // Whether a folder of this search's name is there already (a saved search).
  [[nodiscard]] bool exists() const {
    std::error_code ec;
    return !base_.empty() && std::filesystem::is_directory(base_ / name_, ec);
  }
  [[nodiscard]] std::filesystem::path place() const { return base_ / name_; }
  [[nodiscard]] bool hasBase() const { return !base_.empty(); }

  // Makes the folder the first time it is needed; false when it cannot be.
  bool open() {
    if (!dir.empty()) {
      return true;
    }
    if (tried_ || base_.empty()) {
      return false;
    }
    tried_ = true;
    std::error_code ec;
    std::filesystem::create_directories(base_ / name_, ec);
    if (std::filesystem::is_directory(base_ / name_, ec)) {
      dir = base_ / name_;
    }
    return !dir.empty();
  }

  // Empties the folder (a saved search that cannot be carried on).
  void wipe() {
    removeSearchFolder(base_ / name_);
    dir.clear();
    tried_ = false;
  }

  // Empty till open() succeeds.
  std::filesystem::path dir;
  bool keep = false;

 private:
  std::filesystem::path base_;
  std::string name_;
  bool tried_ = false;
};

// ---------------------------------------------------------------------------
// The level search's sets: every level, run and merged set of the search is
// a sorted KeySet, in memory while the memory budget allows and in a file
// of the search's folder otherwise. The store decides where each new set
// goes and keeps count of what the live sets take.

template <class Key>
using SetPtr = std::shared_ptr<levels::KeySet<Key>>;

template <class Key>
class SetStore {
 public:
  using Set = levels::KeySet<Key>;

  // budget: the memory the sets and the threads' pieces may take together;
  // setCap: the memory the sets alone may take before they go to files (0:
  // the budget). With `share`, the budget is the search's share of it,
  // read each time it is asked for (decision 0028). `files` says how the
  // sets kept are written; the runs of a level being made get the fastest
  // compression there is, when the files are compressed at all.
  SetStore(SearchFolder& folder, std::uint64_t budget, std::uint64_t setCap,
           const MemoryShare* share, const levels::FileOptions& files)
      : folder_(folder), budget_(budget), setCap_(setCap), share_(share), files_(files) {}

  // The tests' full disk (SlideSearch::failWriteAt).
  void failWritesAt(std::uint64_t bytes, bool once) {
    gate_.failAt = bytes;
    gate_.once = once;
    files_.gate = bytes != 0 ? &gate_ : nullptr;
  }

  // Bytes the live sets take in memory, and on disk in the search's folder
  // (not those moved to the offload folder: offloadUsed).
  std::pair<std::uint64_t, std::uint64_t> used() {
    const std::lock_guard<std::mutex> lock(m_);
    return usedLocked();
  }

  // Bytes the live sets moved to the offload folder take there (decision 0050).
  std::uint64_t offloadUsed() {
    const std::lock_guard<std::mutex> lock(m_);
    (void)usedLocked();
    std::uint64_t bytes = 0;
    for (const Entry& e : live_) {
      bytes += e.offload;
    }
    return bytes;
  }

  // Whether a set's file is in the offload folder (decision 0050), not in
  // the search's own: every file the store makes is there, and so is every
  // file of a saved search but those it moved.
  [[nodiscard]] bool away(const Set& set) const {
    return !set.inMemory() && !folder_.dir.empty() && set.path().parent_path() != folder_.dir;
  }

  // A new set for about `estimate` bytes of keys: in memory when the budget
  // allows, else in a file (always a file with `file`). Null when neither
  // can be; failure says why. `kept` false for a set read once and deleted
  // (a run, a stage of a merge) and for one a single thread writes while
  // the search waits for it: its file is compressed fast, not well.
  SetPtr<Key> make(std::uint64_t estimate, bool file = false, bool kept = true) {
    const std::lock_guard<std::mutex> lock(m_);
    const std::uint64_t mem = usedLocked().first;
    const std::uint64_t held = mem + pieces.load(std::memory_order_relaxed) + estimate;
    const std::uint64_t budgetNow = budget();
    bool toMemory = false;
    if (!file && mem + estimate <= setCap() && held <= budgetNow) {
      toMemory = true;
    } else if (folder_.open()) {
      toMemory = false;
    } else if (!file && held <= budgetNow) {
      // nowhere to write: memory until the budget
      toMemory = true;
    } else {
      failure = SlideOutcome::Memory;
      return nullptr;
    }
    std::filesystem::path p;
    if (!toMemory) {
      char name[32];
      std::snprintf(name, sizeof(name), "%06u.keys", fileNumber++);
      p = folder_.dir / name;
    }
    auto set = std::make_shared<Set>();
    levels::FileOptions options = files_;
    if (!kept) {
      options.compression = std::min(options.compression, levels::kRunCompression);
    }
    if (!set->create(p, options)) {
      ioFailed();
      return nullptr;
    }
    // counted as its estimate until it is finished
    live_.push_back({set, toMemory ? estimate : 0, 0, 0});
    return set;
  }

  // How the files of the sets kept are written.
  [[nodiscard]] const levels::FileOptions& fileOptions() const { return files_; }

  // Takes in a set opened from a saved search.
  void adopt(const SetPtr<Key>& set) {
    const std::lock_guard<std::mutex> lock(m_);
    const bool off = away(*set);
    live_.push_back({set, set->memoryBytes(), off ? 0 : set->bytes(), off ? set->bytes() : 0});
  }

  // Finishes a set this store made and takes note of what it came to. The
  // store reads a set only here and in refresh, from the thread that owns
  // it: the other threads' sets are being written meanwhile.
  bool finish(const SetPtr<Key>& set) {
    if (!set->finish()) {
      ioFailed();
      return false;
    }
    refresh(set);
    return true;
  }

  // Takes note of a finished set's size again (after release or reload).
  // The most the files took is kept (peakDisk): a set counts from here on,
  // and the sets it was made from are still there.
  void refresh(const SetPtr<Key>& set) {
    const std::lock_guard<std::mutex> lock(m_);
    bool grew = false;
    for (Entry& e : live_) {
      if (e.set.lock() == set) {
        e.memory = set->memoryBytes();
        const bool off = away(*set);
        const std::uint64_t disk = set->inMemory() || off ? 0 : set->bytes();
        grew = disk > e.disk;
        e.disk = disk;
        e.offload = off ? set->bytes() : 0;
        break;
      }
    }
    if (grew) {
      peakDisk_ = std::max(peakDisk_, usedLocked().second);
    }
  }

  // The most the finished files took since the last call, and at least
  // what they take now: what a level needed on the disk as it was made.
  std::uint64_t takePeakDisk() {
    const std::lock_guard<std::mutex> lock(m_);
    const std::uint64_t now = usedLocked().second;
    const std::uint64_t peak = std::max(peakDisk_, now);
    peakDisk_ = now;
    return peak;
  }

  // The set written to a file instead (a saved search keeps only files);
  // false when it cannot be. `written`, when set, counts its bytes as they
  // go, by the share of its keys copied. One thread writes it while the
  // search waits (a level leaving memory, a pause, a save), so its file is
  // compressed fast, not well: of a long search little was ever in memory.
  bool toFile(SetPtr<Key>& set, std::atomic<std::uint64_t>* written = nullptr) {
    if (!set || !set->inMemory()) {
      return true;
    }
    const std::uint64_t bytes = set->bytes();
    const double perKey =
        static_cast<double>(bytes) / static_cast<double>(std::max<std::size_t>(set->size(), 1));
    std::uint64_t copied = 0;
    std::uint64_t told = 0;
    SetPtr<Key> copy = make(bytes, true, false);
    if (!copy) {
      return false;
    }
    typename Set::Cursor c(*set);
    Key k = 0;
    while (c.next(k)) {
      if (!copy->add(k)) {
        ioFailed();
        return false;
      }
      if (written != nullptr && (++copied & 0xFFFFU) == 0) {
        const auto now = std::min(bytes, static_cast<std::uint64_t>(perKey * static_cast<double>(copied)));
        written->fetch_add(now - told, std::memory_order_relaxed);
        told = now;
      }
    }
    if (c.failed() || !finish(copy)) {
      ioFailed();
      return false;
    }
    if (written != nullptr) {
      written->fetch_add(bytes - told, std::memory_order_relaxed);
    }
    set = copy;
    return true;
  }

  // A failed write taken back: one of a pause's flush of the blocks its
  // halt left expanded (RunBuilder::keep), which loses only what it was to
  // keep when it cannot be written; the search is then saved as it is
  // without it. Only while no other thread writes a set.
  void forgive() {
    const std::lock_guard<std::mutex> lock(errorMutex_);
    failure = SlideOutcome::NoPath;
    error.clear();
  }

  // The write failed: the disk is full, or the folder gone.
  void ioFailed() {
    const std::lock_guard<std::mutex> lock(errorMutex_);
    failure = SlideOutcome::Disk;
    error = folder_.dir.empty()
                ? std::string("The search could not keep its levels.")
                : "Could not write the search's files in " + folder_.dir.string() +
                      ". The disk may be full.";
  }

  // A level in the offload folder could not be read back (decision 0050):
  // the drive or the network share may be gone. Told as Disk, with why.
  void offloadReadFailed(const Set& set) {
    const std::lock_guard<std::mutex> lock(errorMutex_);
    failure = SlideOutcome::Disk;
    error = "Could not read " + set.path().string() +
            ", a level the search moved to its offload folder, to trace the path back: the "
            "drive or network share it is on may not be connected. The search is saved: "
            "connect it, then carry the search on.";
  }

  [[nodiscard]] std::uint64_t budget() const {
    return share_ != nullptr ? std::max<std::uint64_t>(share_->share(), 1) : budget_;
  }
  [[nodiscard]] std::uint64_t setCap() const {
    const std::uint64_t b = budget();
    return setCap_ == 0 ? b : std::min(setCap_, b);
  }

  // Bytes of sorted pieces the expanding threads hold at the moment.
  std::atomic<std::uint64_t> pieces{0};
  // Numbers the files of the folder.
  unsigned int fileNumber = 0;
  // Why a set could not be made: Memory or Disk (NoPath for no failure).
  std::atomic<SlideOutcome> failure{SlideOutcome::NoPath};
  std::string error;

 private:
  // A live set and what it takes, as last noted.
  struct Entry {
    std::weak_ptr<Set> set;
    std::uint64_t memory = 0;
    std::uint64_t disk = 0;
    // in the offload folder: its bytes there (and none on `disk`)
    std::uint64_t offload = 0;
  };

  std::pair<std::uint64_t, std::uint64_t> usedLocked() {
    std::uint64_t mem = 0;
    std::uint64_t disk = 0;
    std::size_t w = 0;
    for (std::size_t i = 0; i < live_.size(); i++) {
      if (live_[i].set.expired()) {
        continue;
      }
      live_[w++] = live_[i];
      mem += live_[i].memory;
      disk += live_[i].disk;
    }
    live_.resize(w);
    return {mem, disk};
  }

  SearchFolder& folder_;
  std::uint64_t budget_;
  std::uint64_t setCap_;
  const MemoryShare* share_;
  levels::FileOptions files_;
  levels::WriteGate gate_;
  std::mutex m_;
  std::mutex errorMutex_;
  std::vector<Entry> live_;
  std::uint64_t peakDisk_ = 0;
};

// Sets merged into one sorted stream, written as parts: a merge of
// `inputs` less what is in any of `subtract`; keys found in any of `filter`
// are dropped (the one-way arrangements found in the levels on disk); the
// first key written that is also in `intersect` is reported (met). Each of
// the threads merges a range of keys, cut where the inputs' block index
// says, into a part of its own; the parts are sorted and disjoint, in order.
// The inputs are let go as soon as they are merged (a run's file goes with
// the last hold on it), so that a level's runs and the stages of its merge
// are not all on the disk at once. `kept` when the parts are to stay (a
// level of the search): their files are compressed well, not fast, by
// every thread at once.
template <class Key>
struct Merge {
  std::vector<SetPtr<Key>> inputs;
  std::vector<SetPtr<Key>> subtract;
  SetPtr<Key> intersect;
  const std::vector<SetPtr<Key>>* filter = nullptr;
  bool kept = false;
  // When set, the keys taken from the inputs are counted in its done (the
  // Solver's progress of the level being merged); unless `counted`, the
  // inputs' keys are added to its total first.
  SlidePhaseProgress* tell = nullptr;
  bool counted = false;
  // When set, the merge ends as soon as this token asks for an abort
  // (cleanup item 18.4): runMerge is then false with nothing of the store
  // marked failed, and what it made is let go. A pause is not heard: the
  // level's merge is finished, so that its expansion is not thrown away.
  const StopToken* abort = nullptr;
  // With `abort`: a pause ends the merge as an abort does. For a merge
  // whose work any stop throws away (recodeLevel: the levels of a saved
  // search written again, begun again by the next run).
  bool abortOnPause = false;
  // With `filter`: also count, for each of its sets, the keys found in it
  // (droppedIn; a search with a window of levels watches its oldest).
  bool perFilter = false;

  std::vector<SetPtr<Key>> parts;
  std::optional<Key> met;
  std::uint64_t produced = 0;
  std::uint64_t dropped = 0;
  // With perFilter: the keys found in each set of `filter`, a key that is
  // in several counted in each; and the keys by the first of the sets, in
  // `filter`'s order, that holds each, a key counted once (with the sets
  // the levels of a search, the newest first: by the newest level that
  // holds it).
  std::vector<std::uint64_t> droppedIn;
  std::vector<std::uint64_t> droppedFirst;
};

// Inputs a merge takes at once: more are merged in stages first, so that a
// level of very many runs does not open them all together.
inline constexpr std::size_t kMaxMergeInputs = 32;
// Keys a merge thread looks up in the filter sets at a time.
inline constexpr std::size_t kFilterBatch = std::size_t{1} << 16;
// Keys a merge counts before it tells them (SlidePhaseProgress): often
// enough for the Solver's percentage, seldom enough to cost nothing. A
// level's merge looks for an abort as often.
inline constexpr std::uint64_t kTellEvery = std::uint64_t{1} << 16;
// Keys the merge into the visited sets takes between two looks at the stop
// token (cleanup item 18.4): one thread's merge, minutes long deep in a
// search, that Pause and Abort waited for.
inline constexpr std::uint64_t kVisitedPollEvery = std::uint64_t{1} << 12;

// The keys of sets.
template <class Key>
std::uint64_t keysOf(const std::vector<SetPtr<Key>>& sets) {
  std::uint64_t n = 0;
  for (const SetPtr<Key>& s : sets) {
    n += s ? s->size() : 0;
  }
  return n;
}

// The bytes sets take where they are (KeySet::bytes: a file, or memory).
template <class Key>
std::uint64_t setBytes(const std::vector<SetPtr<Key>>& sets) {
  std::uint64_t n = 0;
  for (const SetPtr<Key>& s : sets) {
    n += s ? s->bytes() : 0;
  }
  return n;
}

template <class Key>
bool runMerge(Merge<Key>& m, SetStore<Key>& store, ThreadPool& pool, unsigned int threads,
              unsigned int maxParts = 0) {
  using Set = levels::KeySet<Key>;
  // What is told: the keys of the last pass (the inputs as they are, until
  // stages make fewer of them), and those of every stage on the way
  if (m.tell != nullptr && !m.counted) {
    m.tell->total.fetch_add(keysOf(m.inputs), std::memory_order_relaxed);
  }
  // Too many inputs: merged in groups into a few parts each first, so that
  // few files are open at once.
  while (m.inputs.size() > kMaxMergeInputs) {
    const std::uint64_t before = keysOf(m.inputs);
    if (m.tell != nullptr) {
      m.tell->total.fetch_add(before, std::memory_order_relaxed);
    }
    std::vector<SetPtr<Key>> merged;
    for (std::size_t i = 0; i < m.inputs.size(); i += kMaxMergeInputs) {
      Merge<Key> stage;
      const std::size_t end = std::min(i + kMaxMergeInputs, m.inputs.size());
      stage.inputs.assign(m.inputs.begin() + static_cast<std::ptrdiff_t>(i),
                          m.inputs.begin() + static_cast<std::ptrdiff_t>(end));
      stage.tell = m.tell;
      stage.counted = true;
      stage.abort = m.abort;
      stage.abortOnPause = m.abortOnPause;
      if (!runMerge(stage, store, pool, threads, kMaxMergeInputs / 4)) {
        return false;
      }
      merged.insert(merged.end(), stage.parts.begin(), stage.parts.end());
      // merged: the group's files go now, not with the whole stage
      for (std::size_t j = i; j < end; j++) {
        m.inputs[j].reset();
      }
    }
    m.inputs = std::move(merged);
    // the last pass takes what the stages left, fewer keys than they took
    if (m.tell != nullptr) {
      m.tell->total.fetch_sub(before - std::min(before, keysOf(m.inputs)),
                              std::memory_order_relaxed);
    }
  }
  std::uint64_t total = 0;
  std::uint64_t bytes = 0;
  std::uint64_t blocks = 0;
  for (const SetPtr<Key>& s : m.inputs) {
    if (!s->reload()) {
      store.ioFailed();
      return false;
    }
    total += s->size();
    bytes += s->rawBytes();
    blocks += s->blocks();
  }
  for (const SetPtr<Key>& s : m.subtract) {
    if (s && !s->reload()) {
      store.ioFailed();
      return false;
    }
  }
  if ((m.intersect && !m.intersect->reload())) {
    store.ioFailed();
    return false;
  }
  if (m.filter != nullptr) {
    for (const SetPtr<Key>& s : *m.filter) {
      if (!s->reload()) {
        store.ioFailed();
        return false;
      }
    }
  }
  if (total == 0) {
    m.inputs.clear();
    if (m.perFilter && m.filter != nullptr) {
      m.droppedIn.assign(m.filter->size(), 0);
      m.droppedFirst.assign(m.filter->size(), 0);
    }
    return true;
  }
  const unsigned int parts = static_cast<unsigned int>(std::clamp<std::uint64_t>(
      total / (std::uint64_t{1} << 16), 1, maxParts != 0 ? std::min(maxParts, threads) : threads));
  // The cut points: quantiles of a sample of the inputs' block index.
  std::vector<Key> cuts;
  if (parts > 1) {
    std::vector<Key> sample;
    const std::size_t stride = static_cast<std::size_t>(std::max<std::uint64_t>(1, blocks / 4096));
    for (const SetPtr<Key>& s : m.inputs) {
      for (std::size_t b = 0; b < s->blocks(); b += stride) {
        sample.push_back(s->firstKey(b));
      }
    }
    std::sort(sample.begin(), sample.end());
    for (unsigned int p = 1; p < parts; p++) {
      cuts.push_back(sample[sample.size() * p / parts]);
    }
  }

  std::vector<SetPtr<Key>> out(parts);
  std::vector<std::optional<Key>> met(parts);
  std::vector<std::uint64_t> produced(parts, 0);
  std::vector<std::uint64_t> dropped(parts, 0);
  const std::size_t filters = m.perFilter && m.filter != nullptr ? m.filter->size() : 0;
  std::vector<std::vector<std::uint64_t>> droppedIn(parts, std::vector<std::uint64_t>(filters, 0));
  std::vector<std::vector<std::uint64_t>> droppedFirst(parts,
                                                       std::vector<std::uint64_t>(filters, 0));
  std::atomic<bool> failed{false};
  std::atomic<bool> aborted{false};
  const std::uint64_t estimate = bytes / parts + 1;

  forEachIndex(pool, threads, parts, [&](std::size_t p) {
    if (aborted.load(std::memory_order_relaxed)) {
      return;
    }
    const bool hasLo = p > 0;
    const bool hasHi = p + 1 < parts;
    const Key lo = hasLo ? cuts[p - 1] : Key{0};
    const Key hi = hasHi ? cuts[p] : Key{0};
    auto inRange = [&](Key k) { return !hasHi || k < hi; };

    // One cursor per input, the smallest key on top.
    struct In {
      std::unique_ptr<typename Set::Cursor> c;
      Key k = 0;
    };
    std::vector<In> ins(m.inputs.size());
    using Item = std::pair<Key, std::size_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
    for (std::size_t i = 0; i < m.inputs.size(); i++) {
      ins[i].c = hasLo ? std::make_unique<typename Set::Cursor>(*m.inputs[i], lo)
                       : std::make_unique<typename Set::Cursor>(*m.inputs[i]);
      if (ins[i].c->next(ins[i].k) && inRange(ins[i].k)) {
        heap.emplace(ins[i].k, i);
      }
    }
    // The streams to drop keys of, and the one to meet.
    struct Stream {
      std::unique_ptr<typename Set::Cursor> c;
      Key k = 0;
      bool has = false;
      void start(const Set& s, bool seek, Key from) {
        c = seek ? std::make_unique<typename Set::Cursor>(s, from)
                 : std::make_unique<typename Set::Cursor>(s);
        has = c->next(k);
      }
      // Whether k is in the stream, the stream moved on to it.
      bool holds(Key key) {
        while (has && k < key) {
          has = c->next(k);
        }
        return has && k == key;
      }
    };
    std::vector<Stream> subs;
    for (const SetPtr<Key>& s : m.subtract) {
      if (s && s->size() != 0) {
        subs.emplace_back();
        subs.back().start(*s, hasLo, lo);
      }
    }
    Stream inter;
    if (m.intersect && m.intersect->size() != 0) {
      inter.start(*m.intersect, hasLo, lo);
    }

    SetPtr<Key> set = store.make(estimate, false, m.kept);
    if (!set) {
      failed.store(true);
      return;
    }
    // The filter: keys looked up in batches, so that each set is walked
    // once per batch.
    std::vector<std::unique_ptr<typename Set::Reader>> readers;
    if (m.filter != nullptr) {
      for (const SetPtr<Key>& s : *m.filter) {
        readers.push_back(std::make_unique<typename Set::Reader>(*s, std::size_t{1} << 12));
      }
    }
    std::vector<Key> batch;
    std::vector<char> found;
    // with perFilter: what one set alone holds of the batch
    std::vector<char> foundIn;
    auto flushBatch = [&]() {
      if (batch.empty()) {
        return true;
      }
      found.assign(batch.size(), 0);
      for (std::size_t f = 0; f < readers.size(); f++) {
        const bool each = filters != 0;
        if (each) {
          foundIn.assign(batch.size(), 0);
        }
        if (!readers[f]->ok() ||
            // a reader was made for every filter set above:
            // NOLINTNEXTLINE(clang-analyzer-core.CallAndMessage)
            !(*m.filter)[f]->find(batch.data(), batch.size(),
                                  each ? foundIn.data() : found.data(), *readers[f])) {
          return false;
        }
        if (each) {
          for (std::size_t i = 0; i < batch.size(); i++) {
            if (foundIn[i] != 0) {
              // (the sets go in order: the first to hold the key)
              if (found[i] == 0) {
                droppedFirst[p][f]++;
              }
              found[i] = 1;
              droppedIn[p][f]++;
            }
          }
        }
      }
      for (std::size_t i = 0; i < batch.size(); i++) {
        if (found[i] != 0) {
          dropped[p]++;
        } else {
          // (the keys kept rise, batch after batch: the stream follows)
          if (inter.c && !met[p] && inter.holds(batch[i])) {
            met[p] = batch[i];
          }
          produced[p]++;
          if (!set->add(batch[i])) {
            return false;
          }
        }
      }
      batch.clear();
      return true;
    };

    bool ok = true;
    bool haveLast = false;
    Key last = 0;
    // the keys taken, told now and then
    std::uint64_t taken = 0;
    while (ok && !heap.empty()) {
      const Item top = heap.top();
      heap.pop();
      if (++taken == kTellEvery) {
        if (m.tell != nullptr) {
          m.tell->done.fetch_add(taken, std::memory_order_relaxed);
        }
        taken = 0;
        if (aborted.load(std::memory_order_relaxed) ||
            (m.abort != nullptr && (m.abortOnPause ? m.abort->stopRequested()
                                                   : m.abort->kind() == StopKind::Abort))) {
          // the part made so far goes with `set`
          aborted.store(true, std::memory_order_relaxed);
          return;
        }
      }
      const std::size_t i = top.second;
      if (ins[i].c->next(ins[i].k) && inRange(ins[i].k)) {
        heap.emplace(ins[i].k, i);
      }
      const Key k = top.first;
      if (haveLast && k == last) {
        continue;
      }
      haveLast = true;
      last = k;
      bool drop = false;
      for (Stream& s : subs) {
        if (s.holds(k)) {
          drop = true;
          break;
        }
      }
      if (drop) {
        continue;
      }
      if (m.filter != nullptr) {
        // (met among the keys the filter leaves: flushBatch)
        batch.push_back(k);
        if (batch.size() >= kFilterBatch) {
          ok = flushBatch();
        }
      } else {
        if (inter.c && !met[p] && inter.holds(k)) {
          met[p] = k;
        }
        produced[p]++;
        ok = set->add(k);
      }
    }
    ok = ok && flushBatch();
    if (m.tell != nullptr) {
      m.tell->done.fetch_add(taken, std::memory_order_relaxed);
    }
    for (In& in : ins) {
      ok = ok && !in.c->failed();
    }
    for (Stream& s : subs) {
      ok = ok && !s.c->failed();
    }
    ok = ok && (!inter.c || !inter.c->failed()) && store.finish(set);
    if (!ok) {
      failed.store(true);
      return;
    }
    if (set->size() != 0) {
      set->release();
      store.refresh(set);
      out[p] = set;
    }
  });
  if (aborted.load()) {
    // no failure of the store's: the caller hears the abort from its token
    return false;
  }
  if (failed.load()) {
    if (store.failure == SlideOutcome::NoPath) {
      store.ioFailed();
    }
    return false;
  }
  for (unsigned int p = 0; p < parts; p++) {
    if (out[p]) {
      m.parts.push_back(out[p]);
    }
    if (met[p] && !m.met) {
      m.met = met[p];
    }
    m.produced += produced[p];
    m.dropped += dropped[p];
  }
  m.droppedIn.assign(filters, 0);
  m.droppedFirst.assign(filters, 0);
  for (unsigned int p = 0; p < parts; p++) {
    for (std::size_t f = 0; f < filters; f++) {
      m.droppedIn[f] += droppedIn[p][f];
      m.droppedFirst[f] += droppedFirst[p][f];
    }
  }
  m.inputs.clear();
  return true;
}

// The parts of a merge joined into one set (the parts freed); an empty set
// for none. Null when it cannot be made. A file's chunks are copied as
// they are, compressed as the merge wrote them; parts in memory joined
// into a file are written here, by this one thread, so compressed fast.
template <class Key>
SetPtr<Key> joinParts(std::vector<SetPtr<Key>>& parts, SetStore<Key>& store) {
  if (parts.size() == 1) {
    SetPtr<Key> one = std::move(parts[0]);
    parts.clear();
    return one;
  }
  std::uint64_t bytes = 0;
  for (const SetPtr<Key>& p : parts) {
    bytes += p->rawBytes();
  }
  SetPtr<Key> joined = store.make(bytes, false, false);
  if (!joined) {
    return nullptr;
  }
  for (SetPtr<Key>& p : parts) {
    if (!p->reload() || !joined->appendSet(*p)) {
      store.ioFailed();
      return nullptr;
    }
    p.reset();
  }
  parts.clear();
  if (!store.finish(joined)) {
    return nullptr;
  }
  return joined;
}

// ---------------------------------------------------------------------------
// Expanding a level: every thread takes blocks of the level, works out the
// moves of their arrangements and gathers what they reach in sorted pieces;
// the pieces are merged into runs (sets) as they outgrow the thread's share
// of the memory, and the runs are merged into the next level after.

// Keys a thread gathers before sorting them.
inline constexpr std::size_t kPiece = std::size_t{1} << 16;
// Blocks a thread takes from the level at a time.
inline constexpr std::size_t kBlocksPerGrab = 8;
// Arrangements in a level from which the search goes on from the goal too
// (SlideSearch::meetFrom 0).
inline constexpr std::uint64_t kDefaultMeetFrom = 1000000;
// The same with nested slides, where the search from one end has the wider
// levels to fear: it keeps them all, and a grid's loose stops are given up
// for the search from both ends (findSlidePath).
inline constexpr std::uint64_t kNestedMeetFrom = 1;

// A thread's builder of runs. Written for every arrangement the thread
// emits, so the threads' builders, made one after the other, are each made
// in a CacheLineBox (base/cache_line.h): cache lines of its own.
template <class Key>
class RunBuilder {
 public:
  using Set = levels::KeySet<Key>;

  RunBuilder(SetStore<Key>& store, std::uint64_t cap) : store_(store), cap_(cap) {
    raw_.reserve(kPiece);
  }
  ~RunBuilder() { unhold(); }
  RunBuilder(const RunBuilder&) = delete;
  RunBuilder& operator=(const RunBuilder&) = delete;

  bool emit(Key k) {
    raw_.push_back(k);
    return raw_.size() < kPiece || settle();
  }

  // The last pieces merged into a run.
  bool finishAll() { return settle() && flush(); }

  // What became of the pieces a pause's flush was to keep (keep).
  enum class Kept : std::uint8_t { Whole, Aborted, Failed };

  // Bytes of keys the builder holds: its sorted pieces, and the keys not
  // sorted yet (among which a key may still be twice).
  [[nodiscard]] std::uint64_t held() const {
    return bytes_ + std::uint64_t{raw_.size()} * sizeof(Key);
  }

  // The last pieces merged into a run for a pause that halted the expansion
  // and keeps what its blocks done reached (LevelSearch::expand). The run
  // is a file at once, whatever memory is free: a saved search keeps only
  // files, and one thread would write it again otherwise. The bytes of
  // keys taken from the pieces are added to `written` as they go, held()
  // as it was before the call once the run is whole. An abort asked of
  // `stop`, or any request of `drop` (the pause told to keep nothing of
  // the move: SlideSearch::dropKept), ends it (Aborted) with nothing of
  // the store marked failed; a run that cannot be written ends it (Failed)
  // with the store marked as any failed write marks it, which a caller
  // that only loses the pieces by it takes back (SetStore::forgive). The
  // pieces are gone either way.
  Kept keep(const StopToken& stop, std::atomic<std::uint64_t>* written,
            const StopToken& drop = StopToken()) {
    const std::uint64_t all = held();
    gather();
    Keeping how{.stop = &stop, .drop = &drop, .written = written};
    bool ok = true;
    if (!pieces_.empty()) {
      if (onWrite) {
        onWrite(true);
      }
      ok = write(&how);
      if (onWrite) {
        onWrite(false);
      }
    }
    if (how.aborted) {
      return Kept::Aborted;
    }
    if (!ok) {
      return Kept::Failed;
    }
    if (written != nullptr) {
      written->fetch_add(all - how.told, std::memory_order_relaxed);
    }
    return Kept::Whole;
  }

  std::vector<SetPtr<Key>> runs;

  // Told as the builder begins to write a run (true) and once it is written
  // (false), on the thread that emits: the time a thread spends there is no
  // time it expands in (SlideMoveTell::writing).
  std::function<void(bool)> onWrite;
  // Told of each run written, with the bytes it takes where it is (a file,
  // or memory), on the thread that emits (SlideMoveTell::ran).
  std::function<void(std::uint64_t)> onRun;
  // Where the bytes of the sorted pieces the builder holds are counted as
  // well as in the store's (SlideMoveTell::heldCount): set before the first
  // key is emitted, and outliving the builder.
  std::atomic<std::uint64_t>* tellHeld = nullptr;

 private:
  // How a pause's flush writes its run (keep): told as it goes, ended by an
  // abort or a drop; and what it told, and whether one of them ended it.
  struct Keeping {
    const StopToken* stop = nullptr;
    const StopToken* drop = nullptr;
    std::atomic<std::uint64_t>* written = nullptr;
    std::uint64_t told = 0;
    bool aborted = false;
  };

  // Sorts the raw keys into a piece; merges the pieces into a run when they
  // fill the thread's share.
  bool settle() {
    if (raw_.empty()) {
      return true;
    }
    gather();
    return bytes_ < cap_ || flush();
  }

  // Sorts the raw keys into a piece.
  void gather() {
    if (raw_.empty()) {
      return;
    }
    std::sort(raw_.begin(), raw_.end());
    raw_.erase(std::unique(raw_.begin(), raw_.end()), raw_.end());
    const std::uint64_t bytes = std::uint64_t{raw_.size()} * sizeof(Key);
    pieces_.emplace_back(raw_.begin(), raw_.end());
    raw_.clear();
    bytes_ += bytes;
    store_.pieces.fetch_add(bytes, std::memory_order_relaxed);
    if (tellHeld != nullptr) {
      tellHeld->fetch_add(bytes, std::memory_order_relaxed);
    }
  }

  // The pieces' bytes no longer held (written, or gone).
  void unhold() {
    store_.pieces.fetch_sub(bytes_, std::memory_order_relaxed);
    if (tellHeld != nullptr) {
      tellHeld->fetch_sub(bytes_, std::memory_order_relaxed);
    }
    bytes_ = 0;
  }

  bool flush() {
    if (pieces_.empty()) {
      return true;
    }
    if (onWrite) {
      onWrite(true);
    }
    const bool ok = write();
    if (onWrite) {
      onWrite(false);
    }
    return ok;
  }

  // The pieces merged into a run and written; with `keeping`, as a pause's
  // flush writes it (keep): a file, told, and let go where an abort ends it.
  bool write(Keeping* keeping = nullptr) {
    std::uint64_t keys = 0;
    for (const std::vector<Key>& p : pieces_) {
      keys += p.size();
    }
    SetPtr<Key> set = store_.make(keys * 4, keeping != nullptr, false);
    bool ok = set != nullptr;
    if (ok && pieces_.size() == 1) {
      ok = set->addAll(pieces_[0].begin(), pieces_[0].end());
    } else if (ok) {
      using Item = std::pair<Key, std::size_t>;
      std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
      std::vector<std::size_t> at(pieces_.size(), 0);
      for (std::size_t i = 0; i < pieces_.size(); i++) {
        heap.emplace(pieces_[i][0], i);
      }
      bool haveLast = false;
      Key last = 0;
      std::uint64_t taken = 0;
      while (ok && !heap.empty()) {
        const Item top = heap.top();
        heap.pop();
        const std::size_t i = top.second;
        if (++at[i] < pieces_[i].size()) {
          heap.emplace(pieces_[i][at[i]], i);
        }
        if (!haveLast || top.first != last) {
          ok = set->add(top.first);
          last = top.first;
          haveLast = true;
        }
        // (a pause's flush: told now and then, and an abort or a drop looked for)
        if (keeping != nullptr && (++taken & (kTellEvery - 1)) == 0) {
          const std::uint64_t bytes = kTellEvery * sizeof(Key);
          keeping->told += bytes;
          if (keeping->written != nullptr) {
            keeping->written->fetch_add(bytes, std::memory_order_relaxed);
          }
          if (keeping->stop->kind() == StopKind::Abort || keeping->drop->stopRequested()) {
            keeping->aborted = true;
            break;
          }
        }
      }
    }
    const bool cut = keeping != nullptr && keeping->aborted;
    ok = ok && !cut && store_.finish(set);
    if (ok) {
      set->release();
      store_.refresh(set);
    }
    pieces_.clear();
    unhold();
    if (cut) {
      // (the set goes here, with what was written of its file)
      return false;
    }
    if (!ok) {
      if (store_.failure == SlideOutcome::NoPath) {
        store_.ioFailed();
      }
      return false;
    }
    if (set->size() != 0) {
      if (onRun) {
        onRun(set->bytes());
      }
      runs.push_back(set);
    }
    return true;
  }

  SetStore<Key>& store_;
  std::uint64_t cap_;
  std::vector<Key> raw_;
  std::vector<std::vector<Key>> pieces_;
  std::uint64_t bytes_ = 0;
};

// What expanding a level came to. Of an expansion a pause halted that
// keeps the blocks it had expanded (`kept`; SLIDE-PAUSE-KEEP-WORK-PLAN,
// group D): `runs` and `oneWay` are what those blocks reached, all of it;
// the blocks are those from the expansion's first to `watermark`, each
// expanded whole and once, none after it touched; `next` is the first
// arrangement not expanded (that block's first; none when no block is
// left), `keys` the arrangements this expansion expanded, all before
// `next`; and the last runs were written in `flushMs` from `flushBytes` of
// keys the threads still held. Halted otherwise, or failed, or at the goal
// (`hit`), it has no runs; `unwritten` where it would have kept them and
// the last of them could not be written (the failed write is taken back,
// SetStore::forgive, and only what it expanded is lost). Whole, `watermark`
// is the level's blocks and `keys` the arrangements of those this
// expansion took.
template <class Key>
struct Expanded {
  std::vector<SetPtr<Key>> runs;
  std::vector<SetPtr<Key>> oneWay;
  bool hit = false;
  bool halted = false;
  bool failed = false;
  bool kept = false;
  bool unwritten = false;
  std::size_t watermark = 0;
  std::optional<Key> next;
  std::uint64_t keys = 0;
  std::uint64_t flushBytes = 0;
  std::uint64_t flushMs = 0;
};

// ---------------------------------------------------------------------------
// The saved search: the levels it stands on, in the folder, and state.bin
// naming them. A search stopped before its end is saved when it has a
// folder; a search of the same start carries it on.

// One end of a saved search: its depth, its newest two levels and the
// levels it keeps, by file name (of a search with a window of levels: the
// window's levels before those two).
struct SavedSide {
  unsigned int depth = 0;
  std::string prev;
  std::string cur;
  std::vector<std::pair<unsigned int, std::string>> stored;
  // Where each of `stored` is (decision 0050): 0 in the search's folder, k
  // in the folder SavedSearch::offloadDirs[k - 1]. Empty: all in the
  // search's folder.
  std::vector<std::uint32_t> storedAt;
  // Where `prev` and `cur` are, the same way: only a window's `prev` is
  // ever moved (decision 0054), its newest level never; 0 otherwise.
  std::uint32_t prevAt = 0;
  std::uint32_t curAt = 0;
  // Of a search with a window of levels carried on, as the relaxed puzzle's,
  // from a saved search that keeps every level and tells every stop apart
  // (docs/SLIDE-RELAXED-SWITCH-PLAN.md; convertToWindow's `wallLevels`): how
  // deep this end was when it was carried on (its cut; 0 for a search that
  // was not carried on so, and for an end carried on before its first
  // move), and the wall: the levels below its window, told relaxed, that
  // the first level made after is looked up in, by level and file name, the
  // oldest first, kept until that level is whole. They are never in an
  // offload folder. A state with a cut is BTSLSV08.
  unsigned int carriedFrom = 0;
  // (initialized here so that a side made from its first fields alone,
  // as the tests make one, leaves it out without a warning)
  std::vector<std::pair<unsigned int, std::string>> wall{};
};

// The saved search that keeps every level which a search with a window of
// levels was made from (convertToWindow), while the search made is still to
// delete it (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b: it does so by
// itself once it no longer needs it, LevelSearch::freeSource): its name,
// and what it stood at when the search was made from it (each end's depth,
// the start end's first, and the arrangements visited), by which it is
// known again before it is deleted (freeSavedSource). `toFree` false:
// nothing recorded, and nothing is ever deleted for the state: one written
// before this (it reads so), one made to keep the saved search
// (SlideSettings::keepSaved), one whose saved search is deleted or was
// found to be another. `bytes`: what its deletion frees, counted as the
// deletion was begun and written in the state before anything of it went
// (0 until then): a deletion carried on after the program was killed tells
// the whole of it, not what was left to delete, and one that had got to its
// end before the state said so is still told. `window`: 0 for a saved
// search that keeps every level; of a search carried on as the relaxed
// puzzle's from a ranked search with a window of levels (convertToWindow's
// `fromWindow`; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 5), that
// search's window, which it must still keep to be deleted.
struct SavedSource {
  bool toFree = false;
  std::uint64_t searchKey = 0;
  unsigned int depth[2] = {0, 0};
  std::uint64_t visited = 0;
  std::uint64_t bytes = 0;
  unsigned int window = 0;

  bool operator==(const SavedSource&) const = default;
};

// What state.bin holds: whose search it is, its counts and its ends.
struct SavedSearch {
  std::uint64_t problemKey = 0;
  std::uint64_t searchKey = 0;
  std::uint64_t visited = 0;
  std::uint64_t oneWayRepeats = 0;
  unsigned int interval = 1;
  unsigned int fileNumber = 0;
  bool nested = false;
  bool bidirectional = false;
  // The window of levels the search keeps (LevelSearch's, at least
  // kSlideMinWindow); 0 for a search that keeps every level. A search with
  // one has no visited sets.
  unsigned int window = 0;
  // Of a search with a window: SlideSearch::windowEdgeRepeats so far.
  std::uint64_t windowEdgeRepeats = 0;
  SavedSide side[2];
  // The start end's visited sets, and the goal end's (only a search from
  // both ends with nested slides has those).
  std::vector<std::string> visitedSets;
  std::vector<std::string> goalVisitedSets;
  // A search with a window of levels whose two ends met: the state then
  // names no level (none is kept), the ends' depths are the moves of the
  // path's two halves, and it holds the arrangement the ends met at (each
  // piece's place), for each piece the first of the pieces the search kept
  // as one with it (SlideMeeting::alike), and what of the path is made
  // (each empty until it is; sliding_search.cpp's joinHalves): the first
  // half searched on the board itself, from the start to that arrangement;
  // of a meeting of the relaxed puzzle's search, the whole path made of the
  // two halves searched on the board, kept while the relaxed puzzle's halves
  // are searched, and the relaxed puzzle's first half. Of a carried-on
  // search's meeting the ends' cuts stay (SavedSide::carriedFrom; BTSLSV09).
  bool met = false;
  SlideState meeting;
  std::vector<unsigned int> alike;
  std::vector<SlideState> firstHalf;
  std::vector<SlideState> boardPath;
  std::vector<SlideState> relaxedFirstHalf;
  // The search's folders in offload folders that hold levels it keeps
  // (SavedSide::storedAt; decision 0050), as absolute paths, each named as
  // the search's own folder is. A state that names one is BTSLSV05, or with
  // a window of levels BTSLSV07 (decision 0054); a carried-on search's
  // (SavedSide::carriedFrom) is BTSLSV08 with them or without.
  std::vector<std::string> offloadDirs;
  // Of a search carried on as the relaxed puzzle's (SavedSide::carriedFrom
  // above 0 at an end): the arrangements the saved search it was made from
  // had visited, every stop told apart (`visited` counts them, then the
  // relaxed arrangements visited after). In BTSLSV08 and, once its ends
  // have met, in BTSLSV09, which is BTSLSV06 with each end's cut and this.
  std::uint64_t carriedVisited = 0;
  // Of a search with a window of levels made from a saved search that keeps
  // every level: that saved search, while it is still to be deleted
  // (SavedSource). A state with one is BTSLSV08, or once the ends have met
  // BTSLSV09, whether or not it was carried on as the relaxed puzzle's (the
  // cuts are 0 where it was not: a window of the board's own keys); without
  // one, such a window's state is what it always was (BTSLSV03, 07, 06).
  SavedSource source;
  // A search that keeps every level cut for Free Disk and Continue
  // (SlideSettings::freeDisk; cutStateOf): its sides as they were but for
  // the levels it keeps, which are only those a switch takes, no visited
  // sets, and every offload folder it had (named still, so that a deletion
  // finds them: removeSearchFolder). BTSLSV10. Only a switch takes it up
  // (windowFromSaved, then convertToWindow): the level search refuses it.
  // Read from the signature alone too (readState with `whole` false).
  bool cutForSwitch = false;
};

// Which level of an end a saved file is (levelPath).
enum class SavedLevel : std::uint8_t { Prev, Cur };

// The file of the level stored[i] of end `side` (0 the start's) of the
// saved search in `dir`: in that folder, or in the offload folder its
// state names for it (decision 0050).
std::filesystem::path storedPath(const std::filesystem::path& dir, const SavedSearch& st, int side,
                                 std::size_t i);

// The file of the newest level or the one before of end `side`, the same
// way (a window's level before the newest may be moved: decision 0054).
std::filesystem::path levelPath(const std::filesystem::path& dir, const SavedSearch& st, int side,
                                SavedLevel which);

// The search's folders in offload folders that the state of the saved
// search in `dir` names (decision 0050); none when it cannot be read.
std::vector<std::filesystem::path> offloadFoldersOf(const std::filesystem::path& dir);

// What the name of a mark in a saved meeting's folder ends with: an empty
// file beside state.bin saying that a half of the path went on with a
// window of levels (sliding_search.cpp's searchHalf). The level search
// leaves such files where they are when it takes the meeting up.
inline constexpr std::string_view kHalfMark = ".windowed";

// Seconds for the log: "12.3 s".
std::string secondsText(std::chrono::steady_clock::duration d);

// What a saved state names, for the log's debug lines: each end's depth
// and the files of its levels, the visited sets, the counts.
std::string savedText(const SavedSearch& st);

// The files in a folder and their bytes, for the log.
std::string folderText(const std::filesystem::path& dir);

// Writes state.bin through a temporary file of its own, checked once it is
// closed and synced before it replaces the last good state (cleanup item
// 4.1: a write lost at the close left an empty state.bin in its place).
bool writeState(const std::filesystem::path& dir, const SavedSearch& st);

// Reads state.bin; with `whole` false only the keys, enough to tell whose
// search it is.
bool readState(const std::filesystem::path& dir, SavedSearch& st, bool whole);

// The same of the state file `file` of the search folder `dir` (state.bin,
// or what a deletion cut short left of it: kStateDeleting).
bool readStateFile(const std::filesystem::path& file, const std::filesystem::path& dir,
                   SavedSearch& st, bool whole);

// The file beside state.bin that keeps what a pause held on to of the level
// it cut short (SavedParts; docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md,
// groups C and D): the finished passes of a level made in parts
// (SlideSettings::parts), and of the pass it halted the work of the blocks
// expanded. state.bin stays what it is, the search at its last whole level:
// a build without this file, or with an earlier version of it, takes it and
// the files it names for leftovers of the stopped run, deletes them and
// makes the level again from its first pass, losing that level's work and
// nothing else.
inline constexpr std::string_view kPartsFile = "partial.bin";

// Of the pass a pause halted, as kPartsFile holds it (SavedParts::blocks):
// the arrangements of the level expanded before the halt, in order, as far
// as `next`, and the runs of what they reached.
struct SavedBlocks {
  // The blocks expanded, of how many the level had as it was cut into
  // blocks while it was expanded. Told only (the log, the tests): the level
  // is taken up at `next`, never at a block's number, a level written from
  // memory being cut into other blocks by the save.
  std::uint64_t done = 0;
  std::uint64_t of = 0;
  // the arrangements expanded: those of the level before `next`
  std::uint64_t keys = 0;
  // the first arrangement not expanded, keyWords words; empty where every
  // one was
  std::vector<std::uint64_t> next;
  // the runs of what they reached by moves that can be made backwards and
  // by those that cannot: each file's name in the search's folder and its
  // arrangements
  std::vector<std::pair<std::string, std::uint64_t>> runs;
  std::vector<std::pair<std::string, std::uint64_t>> oneWay;
  // the bytes of keys the halt's flush wrote as the last of the runs
  std::uint64_t flushBytes = 0;
  bool operator==(const SavedBlocks&) const = default;
};

// What kPartsFile holds: the level cut short (whose search, which end, how
// deep, the identity of the level it expands, `cur`), the passes it is made
// in with the keys they are cut at, the pass the pause came in, the parts
// the finished ones made, the counts those passes came to, and what the
// pass halted had expanded (`blocks`). Keys are their 64-bit words, the
// least significant first, `keyWords` to a key (1 to 8: keys of 64 to 512
// bits).
//
// Two versions are read. The first (group C's) holds finished passes only:
// at least two passes, at least one done, no `blocks`, no `otherDepth`. The
// second, the one written, holds a level made at once too (one pass, no
// cuts, no parts), with `blocks` wherever nothing else is kept.
struct SavedParts {
  std::uint64_t problemKey = 0;
  std::uint64_t searchKey = 0;
  unsigned int keyWords = 1;
  // the end whose newest level is expanded (0 the start's), as deep as it was
  unsigned int end = 0;
  unsigned int depth = 0;
  // the passes (at least 1) and the one the pause came in, from 0: the
  // passes before it are done
  unsigned int passes = 0;
  unsigned int nextPass = 0;
  // passes - 1 keys, rising, keyWords words each
  std::vector<std::uint64_t> cuts;
  // the finished passes' parts in key order: each file's name in the
  // search's folder and its arrangements
  std::vector<std::pair<std::string, std::uint64_t>> parts;
  // what each finished pass came to (nextPass of them), for the log
  std::vector<std::uint64_t> passSizes;
  // the arrangements the first pass expanded (only it counts them; as far
  // as it went, where it is the pass halted), and the one-way counts of the
  // finished passes (LevelSearch::step)
  std::uint64_t counted = 0;
  std::uint64_t oneWayReached = 0;
  std::uint64_t oneWayNew = 0;
  std::uint64_t edgeRepeats = 0;
  // the first arrangement of the other end's newest level the finished
  // passes met (the lowest: the ranges rise), keyWords words; empty for none
  std::vector<std::uint64_t> met;
  // the level expanded: its file's name, bytes and arrangements
  std::string cur;
  std::uint64_t curBytes = 0;
  std::uint64_t curKeys = 0;
  // the other end's depth in the state the file was written beside (what
  // `met` was looked for in); none in a file of the first version
  std::optional<unsigned int> otherDepth;
  // the blocks expanded of pass `nextPass`; none where the pause kept only
  // passes done (and in a file of the first version)
  std::optional<SavedBlocks> blocks;
  bool operator==(const SavedParts&) const = default;
};

// Writes kPartsFile in `dir` through a temporary file, synced, as state.bin
// is (writeState): after the files it names and the state are on the disk
// (each set's file is synced as it is finished, and this file's sync, a
// full one, covers them). False when it cannot be written, or holds more
// than a reader takes (the old file, if any, is left).
bool writeSavedParts(const std::filesystem::path& dir, const SavedParts& p);

// Reads kPartsFile in `dir`; false when there is none, or it is not whole
// (cut short, damaged: the second version ends in a checksum of its bytes)
// or not a version read here (the level search then makes the level again).
bool readSavedParts(const std::filesystem::path& dir, SavedParts& p);

// Deletes kPartsFile in `dir`, then the parts and runs it names that
// state.bin does not (a part may be the level a later save names, where the
// file was left behind): a switch that does not carry the saved search on
// as it is (convertToWindow's `freeFull`) frees their disk. Nothing else is
// touched.
void dropSavedParts(const std::filesystem::path& dir);

// The bytes dropSavedParts frees in `dir`: kPartsFile and the files it
// would delete with it, each counted where it has no other name. 0 with no
// kPartsFile there. For the room a switch asks for before it drops them.
std::uint64_t savedPartsBytes(const std::filesystem::path& dir);

// Deletes kPartsFile in `dir` alone, the folder synced after it, and
// nothing it names: for the level search that goes on from what it names
// (LevelSearch::forgetSidecar), before any of those files is merged away,
// so that a kPartsFile on the disk never names a file that is gone by the
// search's own doing.
void removeSavedParts(const std::filesystem::path& dir);

// What freeSavedSource did.
enum class SourceEnd : std::uint8_t {
  // The saved search was the one recorded, and is deleted, with its folders
  // in offload folders (but one that could not be found, a drive or share
  // not connected: `why` names it, and what it holds stays there).
  Deleted,
  // Nothing was there to delete: no folder of that name (deleted already:
  // `bytes` is what the record says a deletion begun before freed, 0 where
  // none was begun), or an empty one, which went.
  Gone,
  // What is there is not the saved search recorded (`why` says what it is):
  // it is kept as it is, every file of it, for good.
  Kept,
  // Nothing of it was deleted, for a reason that may pass (`why`): its
  // state could not be read (an error of the disk, not a damaged file), or
  // could not be renamed to begin the deletion. It is as it was, to be
  // tried again.
  Later,
  // A stop was asked for before the deletion began: nothing of it was
  // deleted, to be tried again.
  Held,
  // It was the one recorded and is no saved search any more, but some of
  // its files could not be deleted (`why`): to be tried again.
  Left,
};

// What freeSavedSource did with the folder `dir`: the bytes it freed on the
// disk (the files deleted that had no other name: a file a search with a
// window of levels holds a link to frees nothing; of a deletion that got to
// its end all the saved search took when the deletion was begun, in this
// run or one before it, of one that left files those gone so far), and why
// it was kept or left.
struct SourceFreed {
  SourceEnd end = SourceEnd::Gone;
  std::filesystem::path dir;
  std::uint64_t bytes = 0;
  std::string why;
};

// Deletes the saved search in `dir` that a search with a window of levels
// of the problem `problemKey` was made from (`source`, from that search's
// own state), once that search no longer needs it
// (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b). Only what is still that
// saved search as it was then is deleted: its state.bin is read, and must
// be of the same problem, of the name recorded, a search that keeps every
// level (no window, no meeting; of a source with a window, SavedSource::
// window, that window and no meeting), as deep at each end and with as many
// arrangements visited as recorded. Anything else is kept, every file of
// it: no state.bin, a damaged one, another problem's or start's search, one
// with a window or a meeting, one carried on since. A state that could not
// be read for an error of the disk says nothing of what is there: nothing
// is deleted, and it is for another time (SourceEnd::Later). A folder
// whose deletion was cut short (removeSearchFolder: its state renamed,
// read and checked the same way) is deleted to its end. Then
// removeSearchFolder, the one place a saved search's folder is deleted.
//
// `stop` is looked at once the folder is known for that saved search,
// between the files whose bytes are counted, and last right before the
// deletion begins: a stop asked for by then leaves the saved search as it
// was (SourceEnd::Held). `begun`, when set, is told the bytes the deletion
// frees once they are counted, for the caller to write them in its state
// (SavedSource::bytes) before anything is deleted; and 0 after that when a
// stop then held the deletion off after all.
SourceFreed freeSavedSource(const std::filesystem::path& dir, std::uint64_t problemKey,
                            const SavedSource& source, const StopToken& stop = {},
                            const std::function<void(std::uint64_t)>& begun = {});

// Why a search no longer needs the saved search it was made from
// (freeSourceTold), for what it tells.
enum class SourceDone : std::uint8_t {
  // each of its ends has made a level since the search was made
  Levels,
  // its two ends met, and the path through the arrangement they met at is
  // whole and held to the search's bound
  Path,
  // its two ends met, and a half of the path stopped for the disk: the disk
  // the saved search takes is given to the half
  HalfDisk,
};

// What a search remembers between its tries to delete the saved search it
// was made from (freeSourceTold): what it told already of a deletion left
// for another time, not to tell it at every save.
struct SourceTries {
  bool leftTold = false;
  bool laterTold = false;
};

// freeSavedSource for the search `search` whose folder is `here`, with what
// the search tells of it: the log's lines, SlideSearch::freed and onFreed.
// `source` is the record in the search's state (a copy: `record` changes
// the caller's) and `done` why the search no longer needs the saved search;
// `record` writes the search's state again with the record it is given (the
// bytes counted as the deletion begins).
// What became of the saved search; with Deleted, Gone and Kept nothing is
// left to delete and the caller's state is to say so (the record dropped),
// with Later, Held and Left it stays for another time.
SourceEnd freeSourceTold(SlideSearch& search, std::uint64_t problemKey,
                         const std::filesystem::path& here, SavedSource source, SourceDone done,
                         SourceTries& tries, const StopToken& stop,
                         const std::function<void(const SavedSource&)>& record);

// Whether the saved search `source` records for the problem `problemKey`
// is still in its folder `dir` as a saved search that keeps every level
// (of a source with a window, that window), not met, carried on since or
// not: one a search made from it can still be given up for (joinHalves'
// refusal).
bool savedSourceThere(const std::filesystem::path& dir, std::uint64_t problemKey,
                      const SavedSource& source);

// The folders of `workDir` that hold what is left of a saved search of the
// problem `problemKey` whose deletion was cut short (removeSearchFolder:
// no state.bin, and the state renamed beside what is left): no saved
// search any more, so savedFolders does not list them; discardSaved
// deletes them to their end.
std::vector<std::filesystem::path> cutShortFolders(const std::filesystem::path& workDir,
                                                   std::uint64_t problemKey);

// One level file that a search with a window of levels takes from the saved
// search it is made from (planWindow).
struct WindowLevel {
  // The end it is a level of (0 the start's), and which level.
  int side = 0;
  unsigned int level = 0;
  // Its file's name, in the saved search and in the search made from it;
  // where the file is (the saved search's folder, or an offload folder its
  // state names); its bytes.
  std::string name;
  std::filesystem::path from;
  std::uint64_t bytes = 0;
  // A level of the wall (SavedSide::wall), not of the window.
  bool wall = false;
};

// What convertToWindow would make of a saved search that keeps every level
// (planWindow): the state the search with the window begins with, and the
// level files it takes, the oldest first (by how far each lies below its
// end's newest level, the start end's before the goal end's), with what
// they take as they are and the largest of them.
//
// And what Free Disk and Continue frees before it (SlideSettings::freeDisk;
// docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, item 2): the saved search's state
// cut to those levels (`cut`: cutStateOf; the state as it is where it was
// cut before, which is never cut again), the files of its folder and of its
// folders in offload folders that the cut state does not name (`cutFiles`:
// its visited sets, the levels below those taken, what else a search left
// there; each with the bytes deleting it frees on the disk of `full`), and
// those bytes in all (`cutBytes`: files with no other name; of an offload
// folder only where it is on that disk, its own disk's otherwise, in
// `cutAwayBytes`).
struct CutFile {
  std::filesystem::path file;
  std::uint64_t bytes = 0;
};
struct WindowPlan {
  SavedSearch state;
  std::vector<WindowLevel> levels;
  std::uint64_t bytes = 0;
  std::uint64_t largest = 0;
  // Of a plan from a search with a window of levels (planWindow's
  // `fromWindow`): that window, for the record of it (SavedSource::window);
  // 0 otherwise. Such a plan has no cut.
  unsigned int sourceWindow = 0;
  SavedSearch cut;
  std::vector<CutFile> cutFiles;
  std::uint64_t cutBytes = 0;
  std::uint64_t cutAwayBytes = 0;
};

// The plan of convertToWindow for the saved search in `full`, nothing
// written: `full`'s state.bin is read and its level files are looked at
// (that they are there, and their sizes), its folders listed, no more.
// Refused as convertToWindow says (Errc::InvalidArgument: not such a search,
// or one cut for a switch that keeps fewer levels than this one takes;
// Errc::IoError: a level it names is missing or cannot be looked at).
// `fromWindow` as convertToWindow's.
Result<WindowPlan> planWindow(const std::filesystem::path& full, unsigned int window,
                              unsigned int wallLevels, std::uint64_t problemKey,
                              std::uint64_t fullKey, std::uint64_t windowKey,
                              bool fromWindow = false);

// The state of the saved search `st` that keeps every level, cut to the
// levels `levels` (planWindow's) take (SavedSearch::cutForSwitch): each
// end's depth, newest level and the one before as they are, its kept levels
// only those named among `levels` (with where each is), no visited sets,
// every offload folder kept.
SavedSearch cutStateOf(const SavedSearch& st, const std::vector<WindowLevel>& levels);

// What Free Disk and Continue's cut did (cutForSwitch).
struct SwitchCut {
  // The cut state was written in this call (false where it was there
  // before, or could not be written: `why`).
  bool written = false;
  // Files deleted, and the bytes that freed (WindowPlan's cutBytes, of the
  // files deleted); files that could not be deleted, the first with why.
  std::size_t deleted = 0;
  std::uint64_t freed = 0;
  std::size_t left = 0;
  // A stop was asked for before every file was deleted: those left stay,
  // for a later run to delete (or, before the state was written, nothing
  // changed).
  bool stopped = false;
  std::string why;
};

// Free Disk and Continue's steps (2) and (3) on the saved search in `full`
// planned as `plan` (planWindow): unless its state is cut already, the cut
// state (plan.cut) written as its state.bin, synced and put in place before
// anything goes; then each of plan.cutFiles deleted. `step` is told at each
// step (SlideSearch::onCutStep) before the stop is looked at: once before
// the state is written, once it is, before each file is deleted, and once
// all are. A stop before the state is written leaves everything as it was;
// a state that cannot be written leaves it so too (`why`).
SwitchCut cutForSwitch(const std::filesystem::path& full, const WindowPlan& plan,
                       const StopToken& stop, const std::function<void(SlideCutStep)>& step);

// What convertToWindow put in the folder of the search with a window of
// levels.
struct WindowConversion {
  // The depth of each end, the start end's first.
  unsigned int depth[2] = {0, 0};
  // The level files it holds, their bytes, and how many of them are copies
  // (the rest are hard links to the files of the search that keeps every
  // level).
  unsigned int files = 0;
  std::uint64_t bytes = 0;
  unsigned int copied = 0;
  // How many of them were written again in the window search's keys
  // (LevelRecode): neither links nor copies; and the arrangements those
  // came to (in the relaxed puzzle's keys fewer than they were: the stops
  // of a small piece alone in a cell are one arrangement).
  unsigned int recoded = 0;
  std::uint64_t recodedArrangements = 0;
  // What the levels written again were in the saved search: their bytes
  // and their arrangements.
  std::uint64_t sourceBytes = 0;
  std::uint64_t sourceArrangements = 0;
  // How many of the files are levels of the wall (SavedSide::wall), and
  // whether the search is carried on as the relaxed puzzle's (`wallLevels`
  // given: each end's SavedSide::carriedFrom is its depth).
  unsigned int wall = 0;
  bool carried = false;
};

// A level file written again in other keys (LevelSearch's recodeLevel): the
// bytes of the file and the arrangements in it, and the arrangements of the
// file it was written from.
struct RecodedLevel {
  std::uint64_t bytes = 0;
  std::uint64_t arrangements = 0;
  std::uint64_t sourceArrangements = 0;
};

// How convertToWindow writes the levels of a saved search that keeps every
// level again in the keys of the search with a window of levels made from
// it (ranked keys, from a search that is not ranked; the relaxed puzzle's,
// from the board's own search: LevelSearch's recodeLevel). Empty (no
// `write`): the levels are linked or copied.
struct LevelRecode {
  // Writes the level file `from` again as `to`: what `to` came to, or why
  // it could not be written (Errc::InvalidState: the search was stopped).
  // `from` is never written to.
  std::function<Result<RecodedLevel>(const std::filesystem::path& from,
                                     const std::filesystem::path& to)>
      write;
  // When set, asked once before any level is written, with the bytes the
  // levels to write again take as they are, those of the largest of them,
  // and the bytes the conversion frees before it writes (`leftover`: what a
  // pause kept of a level cut short in the saved search, savedPartsBytes,
  // where it goes): why they cannot be written (no room on the disk), or
  // nothing.
  std::function<std::optional<std::string>(std::uint64_t bytes, std::uint64_t largest,
                                           std::uint64_t leftover)>
      room;
  // When set, told each level once it is written again: which it is, what
  // it came to, and how many of the levels are written now, of how many.
  std::function<void(const WindowLevel& level, const RecodedLevel& written, std::size_t done,
                     std::size_t of)>
      wrote;
  // When set, told each level as it begins to be written again: which it
  // is, how many of the levels are written before it, and of how many.
  std::function<void(const WindowLevel& level, std::size_t done, std::size_t of)> writing;

  explicit operator bool() const { return static_cast<bool>(write); }
};

// The search with a window of `window` levels (LevelSearch's own window,
// at least kSlideMinWindow) and the name `windowKey` made from the saved
// search in `full`, which keeps every level, of the same problem
// (`problemKey`) and start (`fullKey`): a search from both ends with
// nested slides (BTSLSV02). Its folder `windowed`, which must not be there
// yet, gets the newest `window` levels of each end as hard links to the
// full search's files (on one volume no disk is taken and nothing is
// written), else, or with `copy`, as copies; then its state.bin
// (BTSLSV03), which carries the counts on. `full` is left as it was, every
// file of it. Refused with why (Errc::InvalidArgument for a saved search
// that is not such a search, Errc::IoError for a file that could not be
// linked or copied, or a state that could not be written); then `windowed`
// is not left behind. With `recode` each level is written again by it in
// the window search's keys, neither linked nor copied, once it says there
// is room for them (asked before anything is written); a recode that was
// stopped ends the conversion with Errc::InvalidState, `windowed` not left
// behind either.
//
// With `wallLevels` (above 0 only with `recode`, into the relaxed puzzle's
// keys: docs/SLIDE-RELAXED-SWITCH-PLAN.md) the search made is one carried
// on as the relaxed puzzle's: each end takes its newest `wallLevels` levels
// in all, or every level it has when it is not that deep, those below the
// window as its wall (SavedSide::wall), and its SavedSide::carriedFrom is
// its depth; the state is then BTSLSV08. The levels are taken the oldest
// first (WindowPlan), so that a stop loses the least work.
//
// Nothing of `full` or of its folders in offload folders is ever written,
// renamed or deleted (but for what `freeFull` says below): its state.bin is
// read, its level files are looked at, and read (recode), linked or copied
// from. Every file made is a file of
// `windowed`.making itself, under a level's own name (a state that names a
// level by a path is refused: planWindow), and what a conversion that does
// not end well takes away again is `windowed`.making alone.
//
// With `freeFull` the state written names `full` as the saved search the
// search made is to delete once it no longer needs it (SavedSearch::source:
// `fullKey`, each end's depth and what it had visited); the state is then
// BTSLSV08 whatever the keys. Nothing of it is deleted here but what a
// pause kept of the level it cut short (kPartsFile and what it names:
// dropSavedParts), which is the saved search's own, no part of its state,
// and nothing the conversion reads: it goes once the conversion is planned
// and has its room (asked with those bytes as free), before the first file
// is written, so that their disk is the conversion's, and a conversion
// refused before that leaves it. Without `freeFull` it stays, for the saved
// search to go on from as it was.
//
// With `fromWindow` (and `wallLevels`; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md,
// stage 5) the saved search in `full` is one with a window of levels, from
// both ends with nested slides, its ends not met and not carried on as the
// relaxed puzzle's: its window's levels are all it has, so each end takes
// those (`wallLevels` no more than that window: with as many as the window
// made, none below it, the wall is empty and the first level made is
// looked up in the window's levels alone, with no guard), its counts are
// carried on (the window edge's repeats too), and nothing of it is cut.
// The source it is to delete (`freeFull`) records its window.
Result<WindowConversion> convertToWindow(const std::filesystem::path& full,
                                         const std::filesystem::path& windowed,
                                         unsigned int window, std::uint64_t problemKey,
                                         std::uint64_t fullKey, std::uint64_t windowKey,
                                         bool copy, const LevelRecode& recode = {},
                                         unsigned int wallLevels = 0, bool freeFull = false,
                                         bool fromWindow = false);

// The folder a search with a window of levels is made in before it is put
// in place as `windowed` (convertToWindow): `windowed`.making.
std::filesystem::path makingFolderOf(const std::filesystem::path& windowed);

// The bytes of the files in `dir` that have another name as well (a hard
// link to a file of another folder, convertToWindow): deleting them frees
// nothing on the disk.
std::uint64_t sharedFileBytes(const std::filesystem::path& dir);

// The bytes convertToWindow frees before it makes the search in `windowed`:
// those of the files in `windowed`.making, the folder a conversion into
// `windowed` that was cut short (the program killed) left behind, which the
// next one removes first, before it asks whether there is room. Files with
// one name only (a link frees nothing); 0 where there is no such folder.
// Nothing is changed. For the advice before a switch (slideCarryPlan), so
// that it says what the switch would then say.
std::uint64_t leftoverMakingBytes(const std::filesystem::path& windowed);

// For the tests (defined in sliding_search.cpp): level files of the saved
// search that keeps every level of `start`, as findSlidePath saved it with
// `search`'s options (from both ends, nested slides, a grid: the board's own
// puzzle, every stop told apart, in the narrowest key that holds it), each
// `in` written again as its `out` by recodeLevel, in turn: in the keys of
// the relaxed puzzle (SlideSettings::relaxed), or with `relaxed` false in
// ranked keys. On search.threads threads (0: every core) in `budget` bytes
// of memory, stopped by search.stop, told through search.phase. What each
// came to, or why one could not be written (those before it are): the
// board has no such keys (Errc::InvalidArgument), or recodeLevel's own
// refusals. With `fromRanked` (only with `relaxed`) the level files are
// those of that search saved in ranked keys (SlideSettings::ranked or
// rankedDefault), each written in one pass by relaxedLevel.
Result<std::vector<RecodedLevel>> recodeSavedLevels(
    const Puzzle& puzzle, const Problem& problem, const Assembly& start, const SlideSearch& search,
    const std::vector<std::pair<std::filesystem::path, std::filesystem::path>>& levels,
    bool relaxed, std::uint64_t budget, bool fromRanked = false);

}  // namespace sl::sliding::detail
