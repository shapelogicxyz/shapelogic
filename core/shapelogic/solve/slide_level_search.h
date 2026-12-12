// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The level search of the slide search and what a table search is made
/// of (internal to the slide search, cleanup item 21.1): LevelSearch,
/// nameSpace (the tables and the name of a search), tableSearch and
/// tableProbe. They are templates over the key; each key width is compiled
/// in a file of its own (sliding_search_{64,128,192,256,512}.cpp), and the
/// other files that include this one see them through the extern templates
/// at its end.

#include "shapelogic/base/assert.h"
#include "shapelogic/base/cache_line.h"
#include "shapelogic/base/fnv1a.h"
#include "shapelogic/base/log_line.h"
#include "shapelogic/base/save_cadence.h"
#include "shapelogic/base/search_memory.h"
#include "shapelogic/base/system.h"
#include "shapelogic/base/thread_pool.h"
#include "shapelogic/solve/search_sample.h"
#include "shapelogic/solve/slide_board.h"
#include "shapelogic/solve/slide_key.h"
#include "shapelogic/solve/slide_levels.h"
#include "shapelogic/solve/slide_offload.h"
#include "shapelogic/solve/slide_space.h"
#include "shapelogic/solve/slide_store.h"
#include "shapelogic/solve/sliding_search.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace sl::sliding::detail {

// What one arrangement costs the level search in memory, in key sizes, as
// the memory budget is told in arrangements (SlideSearch::maxMemoryStates,
// memoryStates): its place in a level and its share of the pieces and
// merges that make the next.
inline constexpr std::uint64_t kLevelStateKeys = 3;
// The disk the making of a level is taken to need, for each byte the level
// before it came to, until the search has measured it on a level of its
// own (LevelSearch::noteWork); and the margin a measured need is given.
inline constexpr double kLevelWorkRatio = 5;
inline constexpr double kLevelWorkMargin = 1.25;

// The name of a search (nameSpace): FNV-1a (base/fnv1a.h), each value at
// the width its call names, and the start's key by its 64-bit words. The
// width at each call is the one its value had when the names were pinned
// (cleanup item 19.3); tests/unit/solve/test_search_names.cpp pins what
// comes out.
class Fingerprint : public Fnv1a {
 public:
  // A key: its 64-bit words, the least significant first.
  void key(std::uint64_t k) { u64(k); }
#ifdef __SIZEOF_INT128__
  void key(WideKey k) {
    u64(static_cast<std::uint64_t>(k));
    u64(static_cast<std::uint64_t>(k >> 64));
  }
#endif
  template <unsigned int W>
  void key(const BigKey<W>& k) {
    for (const std::uint64_t word : k.w) {
      u64(word);
    }
  }
};

// Whether a search of these tables can go from both ends from its first
// level on: the goal one arrangement and, with nested slides, the moves
// made backwards (which the loose stops have not). What a window of levels
// asks of a search (SlideSettings::window).
template <class Key>
bool meetsFromTheFirstLevel(const SlideSpace<Key>& space) {
  return !space.loose && (!space.nested || space.backMoves) && space.singleGoal().has_value();
}

// The window of levels a level search of these tables keeps (LevelSearch's
// window_), as `search` asks: 0 for none. Without nested slides no move is
// one-way, so nothing is looked for beyond the newest two levels: they are
// the window.
template <class Key>
unsigned int windowOf(const SlideSpace<Key>& space, const SlideSearch& search) {
  if (search.window == 0 || search.oneEnd || !meetsFromTheFirstLevel(space)) {
    return 0;
  }
  return space.nested ? std::max(search.window, kSlideMinWindow) : kSlideMinWindow;
}

// The disk a level search may take in `dir`, its files there already
// taking `own` (decision 0050): the bytes asked for (SlideSettings::
// diskBudget) and the share of the disk's size asked for (diskPercent) held
// together, the smaller counting, then held to the room the disk has
// (diskBudgetFor). The search's budget (LevelSearch::setDiskBudget) and the
// room of a switch that writes a saved search's levels again
// (carryRoomFor). `wanted`: what the two came to (0, none asked for);
// `byPercent`: the share was the smaller, of a disk of `capacity` bytes.
struct SearchDisk {
  DiskBudget disk;
  std::uint64_t wanted = 0;
  bool byPercent = false;
  std::uint64_t capacity = 0;
};

inline SearchDisk searchDiskFor(const SlideSearch& search, const std::filesystem::path& dir,
                                std::uint64_t own) {
  SearchDisk out;
  out.wanted = search.diskBudget;
  if (search.diskPercent > 0) {
    if (const std::optional<std::uint64_t> size = diskCapacityBytes(dir)) {
      const auto share = std::max<std::uint64_t>(
          static_cast<std::uint64_t>(static_cast<double>(*size) * search.diskPercent / 100), 1);
      out.byPercent = out.wanted == 0 || share < out.wanted;
      out.capacity = *size;
      out.wanted = out.wanted == 0 ? share : std::min(out.wanted, share);
    }
  }
  out.disk = diskBudgetFor(dir, out.wanted, own);
  return out;
}

// The keys one pass of a level made in parts keeps (LevelSearch::step,
// SlideSettings::parts): from `lo` on, where the pass has keys below it,
// and below `hi`, where it has keys above.
template <class Key>
struct KeyRange {
  bool hasLo = false;
  bool hasHi = false;
  Key lo = 0;
  Key hi = 0;
  [[nodiscard]] bool holds(Key k) const { return !(hasLo && k < lo) && (!hasHi || k < hi); }
};

// The 64-bit words of a key, as the sidecar of a level a pause cut short
// keeps its keys (SavedParts): as many as the key has, the least
// significant first; keyFromWords makes the key of them again.
template <class Key>
inline constexpr unsigned int kKeyWords = sizeof(Key) * 8 / 64;

template <class Key>
void appendKeyWords(const Key& k, std::vector<std::uint64_t>& out) {
  if constexpr (std::is_same_v<Key, std::uint64_t>) {
    out.push_back(k);
#ifdef __SIZEOF_INT128__
  } else if constexpr (std::is_same_v<Key, WideKey>) {
    out.push_back(static_cast<std::uint64_t>(k));
    out.push_back(static_cast<std::uint64_t>(k >> 64));
#endif
  } else {
    out.insert(out.end(), k.w.begin(), k.w.end());
  }
}

template <class Key>
Key keyFromWords(const std::uint64_t* words) {
  if constexpr (std::is_same_v<Key, std::uint64_t>) {
    return words[0];
#ifdef __SIZEOF_INT128__
  } else if constexpr (std::is_same_v<Key, WideKey>) {
    return (static_cast<WideKey>(words[1]) << 64) | words[0];
#endif
  } else {
    Key k;
    std::copy(words, words + kKeyWords<Key>, k.w.begin());
    return k;
  }
}

// Blocks of a level below which the cuts of a level made in parts are
// quantiles of its keys themselves, not of its blocks' first keys (a block
// has 128 keys: a level of a few blocks would be cut nowhere).
inline constexpr std::size_t kPartSampleBlocks = 64;

// ---------------------------------------------------------------------------
// The full slide search: breadth first, one level at a time, a level being
// every arrangement a given number of moves from the start.
//
//  - Every level is a sorted KeySet (slide_levels.h), delta coded: in
//    memory while the memory budget allows, else a file in the search's
//    folder, so the search is limited by the disk rather than by memory.
//    Only the level being expanded and the one before are needed as the
//    next is made; the threads gather what the moves reach in sorted runs
//    (sets too), and a merge of the runs less those two levels, each
//    thread a range of keys, writes the next level.
//  - A move that one piece makes can always be made backwards, and so can a
//    nested group's unless the group closes round a piece on its way. An
//    arrangement reached by a move that can be made backwards is new unless
//    it is in this level or the one before: had it been reached earlier,
//    the arrangement it came from would have been reached by now too. So
//    only the arrangements reached by the other moves are looked for in the
//    older levels, kept merged into a few sorted sets.
//  - When the goal is one arrangement and a level has grown wide, the
//    search goes on from the goal as well, always growing the narrower end,
//    until the two ends meet (the Panex search's way): the path is as
//    short, and far fewer arrangements are visited. With nested slides the
//    goal end makes the moves backwards (SlideMover::movesBack), where the
//    tables have them (SlideSpace::backMoves), and each end looks for its
//    one-way moves in its own older levels.
//  - The older levels are kept for tracing the path back. Without nested
//    slides, when they outgrow the disk every other one goes (the gaps are
//    filled, when the path is traced, by a small search out from the
//    arrangement at hand); with nested slides every level is needed.
//  - A search stopped before its end is saved in its folder, and a search
//    of the same start carries it on.
//  - With a window of levels (SlideSettings::window; window_) a search from
//    both ends keeps, at each end, only its newest levels, each a set of its
//    own: the one-way moves are looked for in them (Side::stored holds the
//    ones before the newest two), a level goes as it leaves the window, and
//    there are no visited sets and no levels for tracing back. Where the
//    ends meet the search ends with the arrangement they met at
//    (SlideOutcome::Met, SlideSearch::meeting), not with a path: the
//    meeting is saved as its state in place of its levels (saveMeeting),
//    and findSlidePath makes the path of two halves, each a search of its
//    own. An arrangement a one-way move reaches again after it has left the
//    window is taken for new: every level then still holds all a full
//    search's level holds, so the ends meet after the same moves, with more
//    arrangements searched; and a search with no path, which ends when a
//    level comes out empty, could go round such arrangements for ever
//    (decision 0033 has a board that does with a window of 2).
//  - A level can be made in parts (SlideSettings::parts; step): each pass
//    expands the whole newest level and keeps what falls in its range of
//    the keys, so that the runs of a pass, which are most of the disk a
//    level takes as it is made, are a share of what they would be at once.
//    The passes go in key order and their parts join into the level as the
//    parts of one merge do. By default (parts 0), the search takes for each
//    level the fewest passes whose need the disk has free (partsFor), so
//    only where the disk is short, and tells the level so (tellParts).
//  - With an offload folder (SlideSettings::offload; decision 0050) a search
//    that keeps every level moves the levels it keeps only for tracing the
//    path back, once old, to that folder on another disk: copied there by a
//    thread of its own (OffloadMover) as the search goes on, each taking
//    its level's place between two levels (offloadCommit), the file it was
//    in deleted once no saved state names it. The search waits between two
//    levels for the copies when its own disk is short (offloadWait), never
//    reads those levels again before the path is traced, and its state
//    names each where it is.
//  - A search with a window of levels carried on as the relaxed puzzle's
//    from a saved search that keeps every level and tells every stop apart
//    (SlideSettings::windowFromSaved; docs/SLIDE-RELAXED-SWITCH-PLAN.md)
//    begins with that search's newest levels told relaxed, which are not
//    the relaxed puzzle's levels: each end's window and, below it, its wall
//    (Side::wall). The relaxed puzzle is searched outward from them all the
//    same. Before any level is made the two ends are looked through for an
//    arrangement both hold (commonAtCuts): one found is the meeting. The
//    first level made at an end is then looked up, every arrangement of it
//    and not only those of one-way moves, in the end's older levels, the
//    wall's among them (wallLook; step): a move from the edge can land as
//    far back as the wall is deep, a move that can be made backwards too,
//    since the levels below the edge are levels of the board's search. The
//    wall goes once that level is whole, and from the second level on the
//    window is looked in as in any search.
//
// It finds a path with the fewest moves, the same every run (legacySearch
// finds one as short, though not always the same one).

template <class Key>
class LevelSearch {
 public:
  using Set = levels::KeySet<Key>;

  LevelSearch(const SlideSpace<Key>& space, SlideSearch& search, std::uint64_t problemKey,
              std::uint64_t searchKey)
      : s_(space),
        search_(search),
        problemKey_(problemKey),
        searchKey_(searchKey),
        folder_(search.workDir, searchKey),
        store_(folder_,
               search.maxMemoryStates != 0
                   ? search.maxMemoryStates * kLevelStateKeys * sizeof(Key)
                   : memoryBudget(search.memoryBytes, search.highMemory),
               search.memoryLevelBytes,
               search.maxMemoryStates != 0 ? nullptr : search.memoryShare,
               // with nested slides keys are looked up in the levels one at
               // a time: small chunks, so that one costs little
               levels::FileOptions{std::clamp(search.compression, 0, kMaxCompression),
                                   space.nested ? levels::kLookupChunkBytes : levels::kChunkBytes,
                                   nullptr}) {
    store_.failWritesAt(search.failWriteAt, search.failWriteOnce);
    // the folder is the run's from now on, made yet or not (solve.searchFolders)
    if (search.folderUse != nullptr && folder_.hasBase()) {
      heldPlace_ = folder_.place();
      search.folderUse->hold(heldPlace_);
    }
  }
  LevelSearch(const LevelSearch&) = delete;
  LevelSearch& operator=(const LevelSearch&) = delete;
  LevelSearch(LevelSearch&&) = delete;
  LevelSearch& operator=(LevelSearch&&) = delete;
  // The copy under way stops first. A search not kept takes its folders in
  // the offload folder with it (its sets delete their files there after);
  // one kept leaves its folder there unless it is empty.
  ~LevelSearch() {
    mover_.reset();
    // the moved window levels nothing holds go now (those a kept search
    // names have let go of their files), so that the folder there is empty
    // when it is looked at below
    awaySets_.clear();
    std::error_code ec;
    if (!folder_.keep) {
      if (offloadMade_) {
        std::filesystem::remove_all(offloadPlace_, ec);
      }
      for (const std::filesystem::path& p : offloadSeen_) {
        std::filesystem::remove_all(p, ec);
      }
    } else if (offloadMade_) {
      std::filesystem::remove(offloadPlace_, ec);
    }
    // (named from here on while they are there: one not kept goes with
    // folder_, after this)
    if (search_.folderUse != nullptr) {
      if (!heldPlace_.empty()) {
        search_.folderUse->release(heldPlace_);
      }
      if (offloadHeld_) {
        search_.folderUse->release(offloadPlace_);
      }
    }
  }

  // The search; chain gets the path's arrangements, start first, when the
  // goal is found. search_.outcome says how it ended.
  void run(std::vector<Key>& chain) {
    if (search_.pool == nullptr) {
      ownPool_ = std::make_unique<ThreadPool>(
          search_.threads != 0 ? std::min(search_.threads, kMaxThreads) : hardwareThreads());
      pool_ = ownPool_.get();
    } else {
      pool_ = search_.pool;
    }
    threads_ = std::max(
        1U, search_.threads != 0 ? std::min(search_.threads, pool_->cores()) : pool_->cores());
    for (unsigned int i = 0; i <= threads_; i++) {
      movers_.push_back(CacheLineBox<SlideMover<Key>>::make(s_));
    }
    search_.memoryStates = std::max<std::uint64_t>(store_.budget() / (kLevelStateKeys * sizeof(Key)), 1);
    search_.depth = 0;
    search_.diskBytes = 0;
    search_.oneWayRepeats = 0;
    search_.levelInterval = 1;
    search_.saved = false;
    search_.savedAsStopped = false;
    search_.resumed = false;
    search_.levelCut = false;
    search_.savedUnread = false;
    search_.convertedFiles = 0;
    search_.unconvertedFiles = 0;
    search_.outcome = SlideOutcome::NoPath;
    search_.meeting.reset();
    search_.windowEdgeRepeats = 0;
    search_.levelParts = 0;
    search_.partsKept = 0;
    search_.partsTakenUp = 0;
    search_.blocksTakenUp = 0;
    search_.keysTakenUp = 0;
    search_.takenUpRest = 0;
    search_.blocksKept.reset();
    search_.blocksProof.reset();
    search_.grabStopped.reset();
    search_.storeFailure = SlideOutcome::NoPath;
    // the tests' stop inside a move (SlideSearch::stopAtGrab) is a pause
    // asked of a source of this run's own, which everything that hears the
    // search's token hears (decision 0009)
    if (search_.stopAtGrab.on) {
      grabStop_.emplace(search_.stop);
      search_.stop = grabStop_->token();
    }
    search_.offloadedFiles = 0;
    search_.offloadedBytes = 0;
    search_.offloadWaitMs = 0;
    search_.offloadStoppedWhy.clear();
    search_.diskStop.reset();
    search_.halfBuiltRoom.reset();
    search_.wallRepeats.clear();
    goal_ = s_.singleGoal();
    // A window of levels, where the search goes from both ends from its
    // first level on (windowOf).
    window_ = windowOf(s_, search_);
    if (window_ != 0) {
      tellLog(LogLevel::Info,
              "The search keeps a window of its newest " + std::to_string(window_) +
                  " levels at each end and no levels for tracing the path back: where its "
                  "two ends meet it ends with the arrangement they met at, not with a path." +
                  (search_.meetingOnly ? ""
                                       : " The path is then made of two halves, from the start "
                                         "to that arrangement and from it to the goal."));
      // The least window holds the level expanded and the one before, and
      // nothing a one-way move's repeat could be found in: every such
      // repeat is searched again. With a path the ends still meet after its
      // moves; without one the search may go round those arrangements for
      // ever (it does on decision 0033's board), and nothing here can tell.
      if (s_.nested && window_ == kSlideMinWindow) {
        tellLog(LogLevel::Warning,
                "A window of " + std::to_string(window_) +
                    " levels has no level to look the moves that cannot be made backwards up "
                    "in: arrangements they reach again are searched again, and a search of a "
                    "start that cannot reach the goal may never end. A window of 3 or more "
                    "looks them up.");
      }
    } else if (search_.window != 0) {
      tellLog(LogLevel::Info, "The window of levels asked for is not used: this search goes "
                              "from the start alone, and keeps its levels as ever.");
    }
    if (!s_.nested && search_.keepEvery > 1 && window_ == 0) {
      interval_ = search_.keepEvery;
    }
    offloadSetup();

    if (!start()) {
      // not even its first file written: more room is what helps (not for
      // a saved search that could not be read back); a stop before a move a
      // pause cut short went on (halfBuiltHasRoom) has said which
      if (!search_.diskStop) {
        search_.diskHeldToFree = search_.outcome == SlideOutcome::Disk && !search_.savedUnread;
      }
      search_.storeFailure = store_.failure.load();
      return;
    }
    const SlideOutcome end = loop(chain);
    if (search_.phase != nullptr) {
      search_.phase->end();
    }
    if (search_.moveTell != nullptr) {
      search_.moveTell->searching(false);
    }
    // the copies done are the levels' files from here on, the rest dropped
    offloadFinish(end == SlideOutcome::Stopped && search_.stop.kind() == StopKind::Abort);
    search_.outcome = end;
    // a shared budget may have changed as the search ran: the limit it ended at
    search_.memoryStates =
        std::max<std::uint64_t>(store_.budget() / (kLevelStateKeys * sizeof(Key)), 1);
    search_.depth = std::uint64_t{fwd_.depth} + bwd_.depth;
    search_.levelInterval = interval_;
    search_.visited = visited_;
    search_.diskBytes = std::max(search_.diskBytes, store_.used().second);
    search_.levelWorkRatio = workMeasured_ ? workRatio_ : 0;
    // A search that stopped short is saved for a search of the same start
    // to carry on: when paused, when it filled its disk budget or the disk
    // (it stops with room left to save itself, so the user can raise the
    // budget or free space and carry on), and when a file could not be
    // written. By then the files of the level it was making are gone (but
    // for what a pause kept of it, below), so there is room again
    // for what a save writes: it is saved as it stands,
    // at its last whole level. Failing that, the files its last save while
    // it ran named are all still there (pinned_), and it is left as that
    // save has it. An abort throws the search away: it is not written
    // first.
    const bool stopped = end == SlideOutcome::Stopped;
    const bool writeFailed = end == SlideOutcome::Disk && store_.failure == SlideOutcome::Disk;
    // (nor is a search that its guard level ended: guardRefused)
    const bool save = !guardRefused_ &&
                      ((stopped && search_.stop.kind() != StopKind::Abort) ||
                       (end == SlideOutcome::Disk && (diskChosen_ || !folder_.dir.empty())));
    if (writeFailed) {
      // more room on the disk is what helps, not a larger budget
      search_.diskHeldToFree = true;
    }
    // What a pause kept of the level it cut short (step: the passes done
    // of a level made in parts, the blocks done of the pass it halted; or
    // passes taken up, a stop coming before the level went on) is kept by a
    // pause's save alone. It takes room that the save may need: where the
    // save cannot be written with it, it is written without it, as it
    // was before any of it was kept (the state first, the level's work last).
    if (levelKept_ && !(stopped && !aborted())) {
      dropKept();
    }
    // A pause told to keep nothing of the move (dropKept, D.7) saves the
    // search as it would without that work: before its save, and after it
    // (below) where the drop came while it ran.
    if (levelKept_ && dropAsked()) {
      dropAsKept();
    }
    tellKeptSave(SlideKeptStep::Flushed);
    folder_.keep = false;
    bool asLastSaved = false;
    SlideStopProgress* const stopTold = stopped ? search_.stopProgress : nullptr;
    if (stopTold != nullptr) {
      stopTold->move.store(levelKept_ ? movesMade() + 1 : 0, std::memory_order_relaxed);
    }
    bool savedNow = save && saveState(stopTold);
    if (!savedNow && save && levelKept_) {
      tellKeptSave(SlideKeptStep::Unsaved);
      dropKept();
      if (stopTold != nullptr) {
        stopTold->move.store(0, std::memory_order_relaxed);
      }
      savedNow = saveState(stopTold);
      // (the user was told the work is kept: the stop's lines said so; where
      // the search is saved without it either, the lines below say how it
      // stands)
      if (savedNow) {
        tellUnkept("the search could not be saved with it");
      } else {
        tellLog(LogLevel::Warning, "The work of move " + std::to_string(movesMade() + 1) +
                                       " could not be kept (the search could not be saved with "
                                       "it, nor without it).");
      }
    }
    if (savedNow && levelKept_ && dropAsked()) {
      // (the state is the same with the work and without it: the sidecar
      // alone names that work, and is not written)
      dropAsKept();
    }
    if (savedNow) {
      search_.saved = true;
      search_.savedAsStopped = true;
      folder_.keep = true;
      offloadUnlink();
      // And beside it what was kept of the level cut short, named by the
      // sidecar (or it goes). The order is the files (each synced as it was
      // finished), the state, the sidecar: the sidecar is only ever written
      // beside the state it is of, the one that says where the other end
      // stood and which level is expanded, so a run killed anywhere leaves
      // a folder the next run reads safely. Before the state is replaced,
      // the state of before with files it does not name (leftovers); after
      // it and before the sidecar, the new state with the same (the level is
      // made again); a sidecar cut short is never in place (it is written
      // beside and renamed).
      tellKeptSave(SlideKeptStep::StateWritten);
      saveBlocks();
      if (levelKept_ && !saveKept(*levelKept_)) {
        dropKept();
      }
      // (nothing of the move kept after all: the stop no longer tells it)
      if (stopTold != nullptr && !levelKept_) {
        stopTold->move.store(0, std::memory_order_relaxed);
      }
      if (!levelKept_) {
        // (and no sidecar of another state's stays beside this one: none
        // is there but in a folder something else left one in)
        std::error_code ec;
        std::filesystem::remove(folder_.dir / kPartsFile, ec);
      }
      // (written, it is the one of this state from here on)
      sidecarThere_ = false;
      tellKeptSave(SlideKeptStep::Written);
      // the files stay: the sets must not delete them as they go
      forEachLiveSet([](SetPtr<Key>& set) {
        if (set) {
          set->keepFile();
        }
      });
      pinned_.clear();
    } else if (save && !pinned_.empty()) {
      // (as that save has it: nothing of a level cut short kept beside it)
      dropKept();
      search_.saved = true;
      asLastSaved = true;
      folder_.keep = true;
      for (SetPtr<Key>& set : pinned_) {
        set->keepFile();
      }
      pinned_.clear();
    }
    // The ends met: the meeting is the search's state now, in place of the
    // levels, for the path's two halves to be searched from (findSlidePath)
    // in this run or the next (where it cannot be written, the folder stays
    // as the last save while the search ran has it: saveMeeting). Asked for
    // the meeting alone, the search is over, and its folder goes.
    if (end == SlideOutcome::Met && !search_.meetingOnly && folder_.hasBase()) {
      saveMeeting();
    }
    const std::string where = folder_.dir.empty() ? std::string() : " in " + folder_.dir.string();
    const std::string deep = asLastSaved ? "as it was last saved while it ran, " + pinnedDeep_
                                         : deepText();
    if (guardRefused_) {
      tellLog(LogLevel::Error, search_.error);
    } else if (end == SlideOutcome::Disk) {
      tellLog(save && search_.saved ? LogLevel::Warning : LogLevel::Error,
              search_.error + (search_.saved ? " The search is saved" + where + ", " + deep + "."
                                             : " The search could not be saved."));
    } else if (end == SlideOutcome::Memory) {
      tellLog(LogLevel::Warning, "The search reached its memory limit, " + deep +
                                     (search_.error.empty() ? "." : ": " + search_.error));
    } else if (stopped) {
      if (search_.stop.kind() == StopKind::Abort) {
        tellLog(LogLevel::Info, "The search was aborted, " + deep + ".");
      } else if (search_.saved) {
        tellLog(LogLevel::Info, "The search stopped and is saved" + where + ", " + deep + ".");
      } else if (!folder_.dir.empty()) {
        tellLog(LogLevel::Error, "The search stopped, and could not be saved" + where + ", " +
                                     deep + (store_.error.empty() ? "." : ": " + store_.error));
      }
    }
    search_.storeFailure = store_.failure.load();
  }

 private:
  // One end of the search: its two newest levels, how deep it is, and the
  // older levels kept for tracing the path back, by level (with a window of
  // levels: the window's levels before the newest two, the oldest first,
  // which the one-way moves are looked for in).
  struct Side {
    SetPtr<Key> prev;
    SetPtr<Key> cur;
    unsigned int depth = 0;
    std::vector<std::pair<unsigned int, SetPtr<Key>>> stored;
    // With nested slides: the older levels merged into a few sets, largest
    // first, to look in; and the level to merge in next, beside the next
    // move's expansion (the level that left the newest two: ageOut; of a
    // search taken up, the level its saved state left waiting:
    // restoreVisited).
    std::vector<SetPtr<Key>> visited;
    SetPtr<Key> pending;
    // Of a search carried on as the relaxed puzzle's from one that keeps
    // every level (docs/SLIDE-RELAXED-SWITCH-PLAN.md): the depth this end
    // was carried on from (0: it was not, or from its first level), and its
    // wall, the levels below the window by level, the oldest first, which
    // the first level made after is looked up in (wallLook) and which goes
    // once that level is whole (loop). Read from the state and saved again
    // with it (SavedSide::carriedFrom, wall); never moved to an offload
    // folder (offloadable and windowMovable look at `stored` alone).
    unsigned int carriedFrom = 0;
    std::vector<std::pair<unsigned int, SetPtr<Key>>> wall;
  };

  // (Guard: the first level of an end carried on found an arrangement in
  // its guard level; the level is not kept)
  enum class StepEnd : std::uint8_t { Next, Hit, Stopped, Failed, Guard };

  // Of the pass a pause halted (LevelKept::blocks; SLIDE-PAUSE-KEEP-WORK-PLAN,
  // group D): the level's blocks before `watermark` are expanded, each
  // whole and once, and none from it on was touched (expand measures it);
  // `runs` and `oneWay` hold everything they reached in the pass's range of
  // the keys, by the moves that can be made backwards and by those that
  // cannot, as an expansion's runs do, to be merged with the runs of the
  // rest; none of them reached the goal (a move that does ends the
  // step, no pause). `keys`: the arrangements of those blocks, which the
  // pass counted as it went (in the first pass as visited, LevelKept::counted;
  // in a later one as work of its merge).
  //
  // `next`: the first arrangement not expanded (block `watermark`'s first;
  // none where every block is done). What is left of the level is told by
  // it, not by the watermark: the blocks are the level's as it was cut
  // while it was expanded (`of` of them), and the stop's save cuts a level
  // it writes from memory to a file into other blocks (SetStore::toFile
  // fills each, where a level joined from the parts of its merge has short
  // ones), so the same number names other arrangements afterwards. The
  // arrangements before `next` are the `keys` expanded in any cut
  // (expand's `from` takes a level up at an arrangement).
  //
  // flushBytes and flushMs: what the halt's flush wrote, for the log and
  // the tests.
  struct BlocksKept {
    std::size_t watermark = 0;
    std::size_t of = 0;
    std::optional<Key> next;
    std::uint64_t keys = 0;
    std::vector<SetPtr<Key>> runs;
    std::vector<SetPtr<Key>> oneWay;
    std::uint64_t flushBytes = 0;
    std::uint64_t flushMs = 0;
  };

  // Where an expansion takes its level up (expand): at `key`, the first
  // arrangement it expands, those before it left alone wherever the
  // level's blocks are cut; or, with `none`, nothing is left of the level
  // (every block was expanded: its runs are all that is wanted).
  struct ExpandFrom {
    bool none = false;
    Key key = 0;
  };

  // What a pause kept of the level it cut short (levelKept_): the passes
  // done of a level made in parts (`parts`, in key order, with what each
  // came to and what they counted; group C), where the pause came in a
  // later pass; and of the pass it halted, `nextPass`, the blocks done
  // (`blocks`; group D), in any pass. A level made at once is one pass, 0,
  // with no cuts: only its blocks are kept. The cuts are the level's from
  // its first pass on, whichever pass was halted (another count of passes
  // would cut the keys elsewhere, and the blocks done kept only their
  // range's).
  struct LevelKept {
    bool goalEnd = false;
    // the end's depth: the level expanded is its newest
    unsigned int depth = 0;
    unsigned int passes = 0;
    unsigned int nextPass = 0;
    std::vector<Key> cuts;
    std::vector<SetPtr<Key>> parts;
    std::vector<std::uint64_t> passSizes;
    // the arrangements the level has counted as visited (the first pass's,
    // as far as it went), which loop counts out at the stop and in again
    // as the level goes on
    std::uint64_t counted = 0;
    std::uint64_t oneWayReached = 0;
    std::uint64_t oneWayNew = 0;
    std::uint64_t edgeRepeats = 0;
    std::optional<Key> first;
    std::optional<BlocksKept> blocks;
  };

  // What the first level made at an end carried on as the relaxed puzzle's
  // is looked up in besides its newest two levels (wallLook).
  struct WallLook {
    // Every arrangement of the level: in these, the newest first (the
    // level two below the end's newest, then older), and which levels they
    // are.
    std::vector<SetPtr<Key>> every;
    std::vector<unsigned int> levels;
    // The arrangements one-way moves reach: in these, the newest first
    // (`every`, and no fewer than the window's levels before the newest
    // two, which any level looks them up in).
    std::vector<SetPtr<Key>> oneWay;
    // The levels the first level can come back to (C2), the newest two
    // among them, and whether the oldest of `every` is the guard.
    unsigned int back = 0;
    bool guard = false;
  };

  // A set of one key.
  SetPtr<Key> single(Key k) {
    SetPtr<Key> set = store_.make(sizeof(Key));
    if (!set || !set->add(k) || !store_.finish(set)) {
      if (store_.failure == SlideOutcome::NoPath) {
        store_.ioFailed();
      }
      return nullptr;
    }
    return set;
  }

  // Whether the level made next at `side` is the first since the end was
  // carried on as the relaxed puzzle's from a saved search that keeps every
  // level: the end stands at its cut still (an end carried on from its
  // first arrangement, cut 0, has nothing below it: its levels are made as
  // any).
  [[nodiscard]] static bool atCut(const Side& side) {
    return side.carriedFrom != 0 && side.depth == side.carriedFrom;
  }

  // Which level of `side` waits to go into its visited sets (Side::pending,
  // which is set, and one of the levels the end keeps), for the log.
  [[nodiscard]] static unsigned int pendingLevel(const Side& side) {
    for (const auto& [level, set] : side.stored) {
      if (set == side.pending) {
        return level;
      }
    }
    return 0;
  }

  // What the first level made at `side`, an end at its cut d (atCut), is
  // looked up in (docs/SLIDE-RELAXED-SWITCH-PLAN.md, C2).
  //
  // The level is every arrangement one relaxed move from the edge (level d
  // told relaxed) that the end's searched region does not hold. A move
  // from the edge that lands in the region lands on an arrangement whose
  // newest level is d - e - 2 or newer, e being the board's empty cells:
  // the stop moved from is at most e levels below d (a small piece alone in
  // a cell changes stops in one move, and e cells have such pieces), and a
  // move is undone in two. That holds for a move that can be made backwards
  // as for a one-way move, since the levels below the edge are the board's
  // levels, not the relaxed puzzle's. So every arrangement of the level is
  // looked up in the levels d to d - e - 2 (e + 3 of them: wallLevelsFor),
  // the newest two as any level's are (step's `subtract`), the others here:
  // the window's levels before the newest two, then the wall's.
  //
  // SlideSettings::wallExtra levels more are looked in where the end holds
  // them (it took as many along when it was made with the same setting).
  // Where that is more than the level can come back to, and not the end's
  // every level, the oldest looked in is the guard: what is found there and
  // in no newer level says the wall may be too thin (step ends with Guard).
  // An end not that deep holds its every level, and nothing can be missed.
  [[nodiscard]] WallLook wallLook(const Side& side) const {
    WallLook look;
    // the levels the end holds below its newest two, the newest first
    std::vector<std::pair<unsigned int, SetPtr<Key>>> below(side.stored.rbegin(),
                                                           side.stored.rend());
    below.insert(below.end(), side.wall.rbegin(), side.wall.rend());
    SL_ASSERT(s_.model.has_value());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
    look.back = search_.thinWall != 0 ? std::max(search_.thinWall, kSlideMinWindow)
                                      : wallLevelsFor(*s_.model, 0);
    const std::size_t held = below.size() + 2;
    const std::size_t looked = std::min<std::size_t>(
        held, std::size_t{look.back} + std::min(search_.wallExtra, kSlideMaxWallExtra));
    for (std::size_t k = 0; k + 2 < looked; k++) {
      look.every.push_back(below[k].second);
      look.levels.push_back(below[k].first);
    }
    for (std::size_t k = 0; k < std::max(look.every.size(), side.stored.size()); k++) {
      look.oneWay.push_back(below[k].second);
    }
    look.guard = looked > look.back && looked <= side.depth;
    return look;
  }

  // The level `level` of an end among those it holds: its newest two, its
  // window's, its wall's.
  [[nodiscard]] SetPtr<Key> heldLevel(const Side& side, unsigned int level) const {
    if (SetPtr<Key> set = levelAt(side, level)) {
      return set;
    }
    for (const auto& [l, set] : side.wall) {
      if (l == level) {
        return set;
      }
    }
    return nullptr;
  }

  // The lowest key two sets both hold, into `common` (none when they share
  // none): each thread a range of the keys, cut where the first set's block
  // index says, both sets read through once and nothing written. Stopped
  // when the stop token asks (a pause too: nothing is lost by it).
  StepEnd firstCommon(Set& a, Set& b, std::optional<Key>& common) {
    common.reset();
    if (!a.reload() || !b.reload()) {
      store_.ioFailed();
      return StepEnd::Failed;
    }
    if (a.size() == 0 || b.size() == 0) {
      return StepEnd::Next;
    }
    std::vector<Key> cuts;
    const auto ranges = static_cast<std::size_t>(
        std::clamp<std::uint64_t>(a.size() / kTellEvery, 1, threads_));
    for (std::size_t r = 1; r < ranges; r++) {
      const Key cut = a.firstKey(a.blocks() * r / ranges);
      if (cuts.empty() || cuts.back() < cut) {
        cuts.push_back(cut);
      }
    }
    std::vector<std::optional<Key>> hit(cuts.size() + 1);
    // the lowest range that holds a common key so far: those above it end
    std::atomic<std::size_t> lowest{hit.size()};
    std::atomic<bool> failed{false};
    std::atomic<bool> stopped{false};
    SlidePhaseProgress* tell = search_.phase;
    forEachIndex(*pool_, threads_, hit.size(), [&](std::size_t r) {
      const bool hasHi = r + 1 < hit.size();
      const Key hi = hasHi ? cuts[r] : Key{0};
      typename Set::Cursor ca(a);
      typename Set::Cursor cb(b);
      if (r > 0) {
        ca.seek(cuts[r - 1]);
        cb.seek(cuts[r - 1]);
      }
      Key ka = 0;
      Key kb = 0;
      bool ha = ca.next(ka);
      bool hb = cb.next(kb);
      std::uint64_t taken = 0;
      while (ha && hb && (!hasHi || ka < hi)) {
        if (++taken == kTellEvery) {
          if (tell != nullptr) {
            tell->done.fetch_add(taken, std::memory_order_relaxed);
          }
          taken = 0;
          if (search_.stop.stopRequested()) {
            stopped.store(true, std::memory_order_relaxed);
            break;
          }
          if (failed.load(std::memory_order_relaxed) ||
              lowest.load(std::memory_order_relaxed) < r) {
            break;
          }
        }
        if (ka == kb) {
          hit[r] = ka;
          std::size_t was = lowest.load(std::memory_order_relaxed);
          while (r < was && !lowest.compare_exchange_weak(was, r, std::memory_order_relaxed)) {
          }
          break;
        }
        if (ka < kb) {
          ha = ca.next(ka);
        } else {
          hb = cb.next(kb);
        }
      }
      if (tell != nullptr) {
        tell->done.fetch_add(taken, std::memory_order_relaxed);
      }
      if (ca.failed() || cb.failed()) {
        failed.store(true, std::memory_order_relaxed);
      }
    });
    if (failed.load()) {
      store_.ioFailed();
      return StepEnd::Failed;
    }
    if (stopped.load()) {
      return StepEnd::Stopped;
    }
    for (const std::optional<Key>& one : hit) {
      if (one) {
        common = one;
        break;
      }
    }
    return StepEnd::Next;
  }

  // A search carried on as the relaxed puzzle's from a saved search that
  // keeps every level, before it makes a level: the lowest arrangement both
  // ends hold already, into `common` (docs/SLIDE-RELAXED-SWITCH-PLAN.md,
  // C5). The board's search had not met, so its fewest moves are more than
  // the two cuts d and d' together; two stops of one relaxed arrangement,
  // one i deep at the start end and one j deep at the goal end, are at most
  // e moves apart (e the board's empty cells: a small piece alone in a cell
  // changes stops in one move), so the fewest moves are at most i + j + e.
  // Hence only levels with (d - i) + (d' - j) <= e - 1 can hold one in
  // common: each such pair is gone through (firstCommon), the levels of
  // each end its newest e, which it always holds. One found is a meeting
  // at the depths d and d' (loop).
  StepEnd commonAtCuts(std::optional<Key>& common) {
    common.reset();
    SL_ASSERT(s_.model.has_value());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
    const auto e = static_cast<unsigned int>(s_.model->emptyCells());
    std::vector<std::pair<SetPtr<Key>, SetPtr<Key>>> pairs;
    std::uint64_t keys = 0;
    for (unsigned int a = 0; a < e && a <= fwd_.depth; a++) {
      for (unsigned int b = 0; a + b < e && b <= bwd_.depth; b++) {
        const SetPtr<Key> ours = heldLevel(fwd_, fwd_.depth - a);
        const SetPtr<Key> theirs = heldLevel(bwd_, bwd_.depth - b);
        if (ours && theirs) {
          keys += ours->size() + theirs->size();
          pairs.emplace_back(ours, theirs);
        }
      }
    }
    if (search_.phase != nullptr) {
      search_.phase->begin(SlidePhase::Merging, keys);
    }
    const auto began = std::chrono::steady_clock::now();
    StepEnd end = StepEnd::Next;
    for (const auto& [ours, theirs] : pairs) {
      std::optional<Key> one;
      end = firstCommon(*ours, *theirs, one);
      if (end != StepEnd::Next) {
        break;
      }
      if (one && (!common || *one < *common)) {
        common = one;
      }
    }
    // (a wall's level is looked up again when its end's first level is
    // made: no index till then)
    for (Side* side : {&fwd_, &bwd_}) {
      for (auto& [level, set] : side->wall) {
        set->release();
        store_.refresh(set);
      }
    }
    if (search_.phase != nullptr) {
      search_.phase->end();
    }
    if (end == StepEnd::Next) {
      tellLog(LogLevel::Debug,
              "The two ends as they were carried on (the start end " +
                  std::to_string(fwd_.depth) + " moves deep, the goal end " +
                  std::to_string(bwd_.depth) + ") were looked through for an arrangement both "
                  "hold, " + std::to_string(pairs.size()) +
                  (pairs.size() == 1 ? " pair" : " pairs") + " of their levels (" +
                  std::to_string(e) + (e == 1 ? " empty cell" : " empty cells") + "), in " +
                  secondsText(std::chrono::steady_clock::now() - began) + ": " +
                  (common ? "one found." : "none."));
    }
    return end;
  }

  // The words for the levels an end's first level was looked up in, and
  // what it found there (SlideWallRepeats), for the log.
  [[nodiscard]] static std::string wallText(const SlideWallRepeats& found) {
    std::string text = std::string("The first level the ") + (found.goalEnd ? "goal" : "start") +
                       " end made after it was carried on from " + std::to_string(found.cut) +
                       " moves deep was looked up, every arrangement of it, in ";
    if (found.levels.empty()) {
      return text + "its newest two levels alone.";
    }
    text += std::to_string(found.levels.size()) +
            (found.levels.size() == 1 ? " level" : " levels") +
            " below its newest two. Found again, by the newest level that holds each (those a "
            "move that can be made backwards reached + those a one-way move reached; and all "
            "found in the level):";
    for (std::size_t k = 0; k < found.levels.size(); k++) {
      const SlideWallLevel& l = found.levels[k];
      text += std::string(k == 0 ? " " : "; ") + "level " + std::to_string(l.level) +
              (found.guard && k + 1 == found.levels.size() ? ", the guard" : "") + ": " +
              std::to_string(l.twoWay) + " + " + std::to_string(l.oneWay) + " (" +
              std::to_string(l.inLevel) + ")";
    }
    return text + (found.guard ? "." : "; no guard level.");
  }

  // The search's beginning: the saved search carried on, or the start.
  bool start() {
    if (search_.resume && folder_.exists()) {
      const unsigned int interval = interval_;
      const unsigned int fileNumber = store_.fileNumber;
      const auto began = std::chrono::steady_clock::now();
      restoreVisitedTime_ = {};
      const Resumed resumed = resume();
      if (search_.pickingUpSince != nullptr) {
        search_.pickingUpSince->store(0, std::memory_order_relaxed);
      }
      if (resumed == Resumed::Yes) {
        search_.resumed = true;
        // What a pause kept of the level is held from here on, and its
        // sidecar stays beside the state while every file it names is as it
        // was: until the pass the level goes on with is expanded and its
        // merges take the runs (step: forgetSidecar). A run killed before
        // that leaves the folder the pause left, with leftovers, and the
        // next run takes the same work up again.
        tellKeptTakeUp(SlideTakeUpStep::TakenUp);
        tellCarried();
        takeUpSource(false);
        // how long it took, and how much of that the visited sets (read
        // back, and looked in for the levels that are to be there): what a
        // save point followed by a continue costs a deep search. The level
        // that waited to go into them is no part of it: it goes in beside
        // the first move, as it would have in the run that stopped, and is
        // told here, then again once it is in (loop).
        std::string waited;
        for (const Side* side : {&fwd_, &bwd_}) {
          if (side->pending) {
            waited += std::string(waited.empty() ? "" : "; ") + "the " +
                      (side == &fwd_ ? "start" : "goal") + " end's level " +
                      std::to_string(pendingLevel(*side)) + ", " +
                      std::to_string(side->pending->size()) + " arrangements";
          }
        }
        takenUpWaits_ = !waited.empty();
        tellLog(LogLevel::Info,
                "Carried on the saved search in " + folder_.dir.string() + ": the start end " +
                    std::to_string(fwd_.depth) + " moves deep" +
                    (bidirectional_ ? ", the goal end " + std::to_string(bwd_.depth) : "") +
                    ", " + visitedText() + ". Taken up in " +
                    secondsText(std::chrono::steady_clock::now() - began) + ", of which " +
                    secondsText(restoreVisitedTime_) + " for the visited sets." +
                    (waited.empty() ? std::string()
                                    : " What waited to go into them goes in beside the first "
                                      "move (" + waited + ")."));
        return true;
      }
      if (resumed == Resumed::Met) {
        // Its two ends met in the run that saved it: nothing is left to
        // search here. The folder stays, with the meeting, for the halves
        // of the path; asked for the meeting alone, the search is over.
        search_.resumed = true;
        tellCarried();
        takeUpSource(true);
        search_.visited = visited_;
        search_.depth = std::uint64_t{fwd_.depth} + bwd_.depth;
        search_.outcome = SlideOutcome::Met;
        // the depth it stands at, told as a search carried on tells its own
        if (search_.depthProgress != nullptr) {
          search_.depthProgress->store(search_.depth, std::memory_order_relaxed);
        }
        if (search_.onDepth) {
          search_.onDepth(search_.depth);
        }
        SlideMeeting meeting = meetingAt(metAt_);
        tellLog(LogLevel::Info,
                "Carried on the saved search in " + folder_.place().string() +
                    ": its two ends had met, the start end " + std::to_string(fwd_.depth) +
                    " moves deep and the goal end " + std::to_string(bwd_.depth) +
                    (carried() ? " (carried on as the relaxed puzzle's from " +
                                     std::to_string(fwd_.carriedFrom) + " and " +
                                     std::to_string(bwd_.carriedFrom) + " moves deep; "
                               : std::string(" (")) +
                    visitedText() + ").");
        if (search_.meetingOnly) {
          folder_.wipe();
        } else {
          meeting.saved = folder_.place().string();
        }
        search_.meeting = std::move(meeting);
        return false;
      }
      if (resumed == Resumed::NoRoom) {
        // The move a pause cut short has not the room to go on from what
        // it kept (halfBuiltHasRoom): the search stops for the disk before
        // it, as one stops between two levels, and nothing is written:
        // state.bin, the sidecar and every file they name are as they were
        // found, so the next Continue takes the same work up once there is
        // room (or makes the move again, the work dropped: dropHalfBuilt).
        search_.visited = visited_;
        search_.depth = std::uint64_t{fwd_.depth} + bwd_.depth;
        if (search_.depthProgress != nullptr) {
          search_.depthProgress->store(search_.depth, std::memory_order_relaxed);
        }
        if (search_.onDepth) {
          search_.onDepth(search_.depth);
        }
        folder_.keep = true;
        search_.saved = true;
        search_.outcome = SlideOutcome::Disk;
        tellLog(LogLevel::Warning,
                search_.error + " The search is saved in " + folder_.place().string() + ", " +
                    deepText() + ", with the work of move " +
                    std::to_string(search_.depth + 1) + " so far.");
        return false;
      }
      // Nothing of what resume took up stays: an end's depth and levels,
      // the visited sets (their files are kept: resume saw to that).
      fwd_ = Side{};
      bwd_ = Side{};
      bidirectional_ = false;
      interval_ = interval;
      visited_ = 0;
      carriedVisited_ = 0;
      source_ = SavedSource{};
      search_.oneWayRepeats = 0;
      search_.windowEdgeRepeats = 0;
      store_.fileNumber = fileNumber;
      if (resumed == Resumed::Stopped) {
        // Stopped while a level went into the visited sets before anything
        // was searched (restoreVisited: an older level of a search saved by
        // an earlier version; cleanup item 18.4). Nothing was searched and
        // nothing is written: state.bin and every file it names are as
        // they were found, so the next run takes the same saved search up
        // (what was merged meanwhile is in files the state does not name,
        // or in memory: it goes). An abort throws the search away, as one
        // that comes while it runs does (run): the folder goes with it.
        const bool abort = search_.stop.kind() == StopKind::Abort;
        folder_.keep = !abort;
        search_.saved = !abort;
        search_.outcome = SlideOutcome::Stopped;
        tellLog(LogLevel::Info,
                abort ? "The search was aborted while its saved search was taken up."
                      : "The search stopped while its saved search in " +
                            folder_.place().string() +
                            " was taken up: it is kept as it was saved.");
        return false;
      }
      if (resumed == Resumed::No) {
        // A saved search is days of work, and what could not be read now
        // may be read later (a drive that dropped out, a file this version
        // does not know): it is never deleted for that. The search ends
        // here, with why, and the saved search stays as it is.
        folder_.keep = true;
        search_.savedUnread = true;
        search_.outcome = SlideOutcome::Disk;
        search_.error = "The saved search in " + folder_.place().string() +
                        " could not be carried on: " + resumeWhy_ + ". It is kept as it is.";
        tellLog(LogLevel::Error, search_.error);
        return false;
      }
      tellLog(LogLevel::Info, "The search folder " + folder_.place().string() + " (" +
                                  folderText(folder_.place()) +
                                  ") holds no saved search, only files of a search that was "
                                  "never saved: they are deleted, and the search begins at the "
                                  "start.");
      folder_.wipe();
    } else if (folder_.exists()) {
      tellLog(LogLevel::Info, "The search folder " + folder_.place().string() + " (" +
                                  folderText(folder_.place()) +
                                  ") held an earlier search, which this one does not carry on: "
                                  "it is deleted, and the search begins at the start.");
      folder_.wipe();
    }
    fwd_.cur = single(s_.startCanon);
    if (!fwd_.cur) {
      search_.outcome = store_.failure;
      search_.error = store_.error;
      return false;
    }
    // (a window of levels keeps none for tracing back: the start is its
    // newest level, and leaves the window as any other does)
    if (window_ == 0) {
      fwd_.stored.emplace_back(0, fwd_.cur);
    }
    return true;
  }

  // What resume found in the folder.
  enum class Resumed : std::uint8_t {
    Yes,      // the saved search, taken up
    Nothing,  // no saved search: files of a search that was never saved
    No,       // a saved search that cannot be carried on; resumeWhy_ says why
    Stopped,  // a saved search, left as it was: a stop came while it was taken up
    Met,      // a saved search whose two ends had met: metAt_ and the depths
    NoRoom,   // a saved search, left as it was: no room for the move a pause cut short
  };

  // How a merge into the visited sets ended (insertVisited).
  enum class VisitedEnd : std::uint8_t {
    Whole,    // the level is in
    Stopped,  // the stop token ended it; the sets are as valid as before
    Failed,   // a set could not be read or written
  };

  // Takes up the saved search in the folder. One that cannot be carried on
  // (not this search's, a file that could not be read or is not whole) is
  // left as it was found, every file of it, with why in resumeWhy_.
  Resumed resume() {
    std::map<std::string, SetPtr<Key>> opened;
    auto fail = [this, &opened](std::string why) {
      resumeWhy_ = std::move(why);
      // the files stay: the sets must not delete them as they go (what
      // was taken up of a level a pause cut short too, with its sidecar)
      for (auto& [name, set] : opened) {
        set->keepFile();
      }
      keepKeptFiles();
      return Resumed::No;
    };
    std::error_code stateEc;
    if (!std::filesystem::exists(folder_.place() / "state.bin", stateEc) && !stateEc) {
      return Resumed::Nothing;
    }
    SavedSearch st;
    if (!readState(folder_.place(), st, true)) {
      return fail("its state.bin could not be read or is damaged");
    }
    if (st.searchKey != searchKey_ || st.problemKey != problemKey_) {
      return fail("it is the saved search of another problem or start");
    }
    if (st.cutForSwitch) {
      // (its visited sets and older levels are gone: SlideSettings::freeDisk)
      return fail("it was cut to free its disk for the switch to newest moves only (Free Disk and "
                  "Continue), and only that switch carries it on (--slide-window-from-saved, or "
                  "Continue with the same options as the run that cut it)");
    }
    if (st.nested != s_.nested) {
      return fail(st.nested ? "it was saved with nested slides, and this search has none"
                            : "it was saved without nested slides, and this search has them");
    }
    // (the window is a part of the name, so this is a state that is not
    // what its folder says)
    if (st.window != window_) {
      return fail(st.window == 0
                      ? "it was saved with every level kept, and this search keeps a window "
                        "of " + std::to_string(window_) + " levels"
                      : "it was saved with a window of " + std::to_string(st.window) +
                            " levels, and this search keeps " +
                            (window_ == 0 ? std::string("every level")
                                          : "a window of " + std::to_string(window_)));
    }
    tellLog(LogLevel::Debug, "Reading the saved search in " + folder_.place().string() + " (" +
                                 folderText(folder_.place()) + "): its state.bin names " +
                                 savedText(st) + ".");
    if (st.met) {
      // (a state with a window, so this search has one, and both ends)
      if (st.meeting.places.size() != s_.n || st.alike.size() != s_.n) {
        return fail("the arrangement its two ends met at is not one of this search's pieces");
      }
      // What the state holds is taken only as what this search would have
      // written (a file may be damaged, or not this version's): every
      // piece at a place its tables know, the arrangement the one the
      // search stands for it by, the copies its own, and the depths ones
      // the arrangement can have (an end with no move is at its own
      // arrangement, and only there: the ends meet at the fewest moves).
      const std::optional<Key> at = keyOfSaved(st.meeting);
      if (!at || !samePlaces(s_.decode(*at), st.meeting) ||
          st.alike != meetingAt(st.meeting).alike) {
        return fail("the arrangement its two ends met at is not one this search can reach");
      }
      // (carried on as the relaxed puzzle's, the ends may have met as they
      // stood, at their cuts, on an arrangement of an end's own levels: the
      // end itself among them, at depths that are no more than those cuts)
      const bool cut = st.side[0].carriedFrom != 0 || st.side[1].carriedFrom != 0;
      if (cut && (window_ == 0 || !s_.relaxed)) {
        return fail("it was carried on as the relaxed puzzle's search with a window of levels, "
                    "which this search is not");
      }
      const auto endAt = [&](int i, bool there) {
        const SavedSide& side = st.side[i];
        return (side.depth == 0) == there ||
               (cut && there && side.depth == side.carriedFrom &&
                st.side[1 - i].depth == st.side[1 - i].carriedFrom);
      };
      if (!endAt(0, *at == s_.startCanon) || !endAt(1, goal_ && *at == *goal_)) {
        return fail("the moves its two ends had made (" + std::to_string(st.side[0].depth) +
                    " and " + std::to_string(st.side[1].depth) +
                    ") are not those of the arrangement they met at");
      }
      // The state names no file. A level's file is still there when the run
      // that met ended before its levels went: it goes now. (The marks of
      // the halves that went on with a window stay: kHalfMark.)
      std::error_code ec;
      for (const auto& e : std::filesystem::directory_iterator(folder_.place(), ec)) {
        if (e.path().filename() != "state.bin" && e.path().extension() != kHalfMark) {
          std::filesystem::remove(e.path(), ec);
        }
      }
      fwd_.depth = st.side[0].depth;
      bwd_.depth = st.side[1].depth;
      fwd_.carriedFrom = st.side[0].carriedFrom;
      bwd_.carriedFrom = st.side[1].carriedFrom;
      carriedVisited_ = st.carriedVisited;
      source_ = st.source;
      useSource();
      bidirectional_ = true;
      visited_ = st.visited;
      search_.oneWayRepeats = st.oneWayRepeats;
      search_.windowEdgeRepeats = st.windowEdgeRepeats;
      metAt_ = st.meeting;
      takenUp_ = std::move(st);
      return Resumed::Met;
    }
    // this search's own: taken up from here (start() says when it is)
    if (search_.pickingUpSince != nullptr) {
      search_.pickingUpSince->store(slideClockMs(), std::memory_order_relaxed);
    }
    if (!folder_.open()) {
      return fail("its folder could not be opened");
    }
    // why a set could not be opened: the file gone, not read, or not whole
    std::string setWhy;
    // `away`: a level moved to the offload folder (decision 0050), that
    // file; it is not read here (only when the path is traced back), only
    // found; but a window's level, read at every level, is opened there
    // (decision 0054)
    auto openSet = [&](const std::string& name, SetPtr<Key>& into,
                       const std::filesystem::path& away = {}) {
      if (name.empty()) {
        into.reset();
        return true;
      }
      const std::filesystem::path file = away.empty() ? folder_.dir / name : away;
      const std::string key = away.empty() ? name : away.string();
      const auto it = opened.find(key);
      if (it != opened.end()) {
        into = it->second;
        return true;
      }
      auto set = std::make_shared<Set>();
      set->setThrottle(away.empty() ? nullptr : throttle_.get());
      if (!away.empty() && !(window_ != 0 ? set->open(file) : set->openLater(file))) {
        const levels::SetFault fault = set->fault();
        set->keepFile();
        std::error_code ec;
        const bool folder = std::filesystem::is_directory(file.parent_path(), ec);
        const bool there = folder && std::filesystem::exists(file, ec);
        setWhy = name + ", moved to the offload folder " + file.parent_path().string() + ", " +
                 (there    ? std::string(fault == levels::SetFault::Unread
                                             ? "could not be read there"
                                             : "is not a whole level file there")
                  : folder ? std::string("is not there")
                           : std::string("cannot be found: that folder is not there (a drive or "
                                         "network share that is not connected?). Connect it, "
                                         "then carry the search on"));
        return false;
      }
      if (away.empty() && !set->open(file)) {
        const levels::SetFault fault = set->fault();
        const int error = set->faultError();
        set->keepFile();
        std::error_code ec;
        const bool there = std::filesystem::exists(file, ec) && !ec;
        const std::uintmax_t bytes = there ? std::filesystem::file_size(file, ec) : 0;
        const std::string size = " (" + std::to_string(ec ? 0 : bytes) + " bytes)";
        if (!there) {
          setWhy = name + " is missing";
        } else if (fault == levels::SetFault::Newer) {
          setWhy = name + " was written by a later version of the program, whose level files "
                          "this one does not read";
        } else if (fault == levels::SetFault::Unread) {
          // the system's own words tell a drive that dropped out from a
          // read it refused
          setWhy = name + " could not be read" + size +
                   (error != 0 ? ": " + std::generic_category().message(error) : "");
        } else {
          setWhy = name + " is not a whole level file" + size;
        }
        return false;
      }
      store_.adopt(set);
      if (!away.empty()) {
        placeAway(set);
      }
      opened.emplace(key, set);
      into = set;
      return true;
    };
    Side* sides[2] = {&fwd_, &bwd_};
    for (int i = 0; i < 2; i++) {
      Side& side = *sides[i];
      const SavedSide& saved = st.side[i];
      const std::string end = i == 0 ? "the start end" : "the goal end";
      side.depth = saved.depth;
      const std::string deep = " (" + std::to_string(saved.depth) + " moves deep)";
      // (only a window's level before the newest is ever moved: decision 0054)
      const auto awayAt = [&](std::uint32_t at, SavedLevel which) {
        return at != 0 ? levelPath(folder_.place(), st, i, which) : std::filesystem::path();
      };
      if (!openSet(saved.prev, side.prev, awayAt(saved.prevAt, SavedLevel::Prev)) ||
          !openSet(saved.cur, side.cur, awayAt(saved.curAt, SavedLevel::Cur))) {
        std::string why = setWhy;
        why.append(", one of the two newest levels of ").append(end).append(deep);
        return fail(std::move(why));
      }
      for (std::size_t k = 0; k < saved.stored.size(); k++) {
        const auto& [level, name] = saved.stored[k];
        const bool away = k < saved.storedAt.size() && saved.storedAt[k] != 0;
        SetPtr<Key> set;
        if (!openSet(name, set, away ? storedPath(folder_.place(), st, i, k) : std::filesystem::path())) {
          std::string why = setWhy;
          why.append(", level ").append(std::to_string(level)).append(" of ").append(end).append(deep);
          return fail(std::move(why));
        }
        // a window's levels are the ones before the newest two, each once,
        // in order: one too few would let repeats through unseen
        if (window_ != 0 &&
            (level + 2 > saved.depth || level + window_ <= saved.depth ||
             (!side.stored.empty() && side.stored.back().first >= level))) {
          std::string why = "level ";
          why.append(std::to_string(level))
              .append(" of ")
              .append(end)
              .append(deep)
              .append(" is not a level of its window of ")
              .append(std::to_string(window_));
          return fail(std::move(why));
        }
        side.stored.emplace_back(level, set);
      }
      if (window_ != 0 && saved.depth >= 2 &&
          side.stored.size() != std::min(window_ - 2, saved.depth - 1)) {
        return fail(end + deep + " does not name every level of its window of " +
                    std::to_string(window_));
      }
      // Carried on as the relaxed puzzle's from a search that keeps every
      // level: the cut, and the wall while the first level after it is not
      // made, the levels just below the window, each once, in order.
      if ((saved.carriedFrom != 0 || !saved.wall.empty()) && (window_ == 0 || !s_.relaxed)) {
        return fail("it was carried on as the relaxed puzzle's search with a window of levels, "
                    "which this search is not");
      }
      side.carriedFrom = saved.carriedFrom;
      for (std::size_t k = 0; k < saved.wall.size(); k++) {
        const auto& [level, name] = saved.wall[k];
        SetPtr<Key> set;
        if (!openSet(name, set)) {
          std::string why = setWhy;
          why.append(", level ")
              .append(std::to_string(level))
              .append(" of the wall of ")
              .append(end)
              .append(deep);
          return fail(std::move(why));
        }
        if (saved.depth != saved.carriedFrom ||
            level + window_ + (saved.wall.size() - 1 - k) != saved.depth) {
          std::string why = "level ";
          why.append(std::to_string(level))
              .append(" of ")
              .append(end)
              .append(deep)
              .append(" is not a level of its wall, below its window of ")
              .append(std::to_string(window_));
          return fail(std::move(why));
        }
        // (looked up when the end's first level is made: no index till then)
        if (set.use_count() == 2) {
          set->release();
          store_.refresh(set);
        }
        side.wall.emplace_back(level, set);
      }
    }
    for (int i = 0; i < 2; i++) {
      for (const std::string& name : i == 0 ? st.visitedSets : st.goalVisitedSets) {
        SetPtr<Key> set;
        if (!openSet(name, set)) {
          return fail(setWhy + ", one of the sets of what " +
                      (i == 0 ? "the start end" : "the goal end") + " has visited");
        }
        sides[i]->visited.push_back(set);
      }
    }
    if (!fwd_.cur || (st.bidirectional && !bwd_.cur)) {
      return fail("it names no newest level for one of its ends");
    }
    bidirectional_ = st.bidirectional;
    // a goal end needs the goal, and with nested slides the moves backwards
    if (bidirectional_ && (!goal_ || (s_.nested && !s_.backMoves))) {
      return fail("it was searched from both ends, which this search cannot be");
    }
    interval_ = st.interval;
    visited_ = st.visited;
    carriedVisited_ = st.carriedVisited;
    source_ = st.source;
    useSource();
    search_.oneWayRepeats = st.oneWayRepeats;
    search_.windowEdgeRepeats = st.windowEdgeRepeats;
    store_.fileNumber = st.fileNumber;
    // what a pause kept of the level it cut short, where it is of this
    // state's level (beside it, its files and the sidecar)
    std::set<std::string> partsFiles;
    takeUpKept(st, opened, partsFiles);
    // files neither the state nor what was taken up names are leftovers of
    // the stopped run
    std::error_code ec;
    std::string leftovers;
    unsigned int removed = 0;
    for (const auto& e : std::filesystem::directory_iterator(folder_.dir, ec)) {
      const std::string name = e.path().filename().string();
      if (name != "state.bin" && opened.find(name) == opened.end() &&
          !partsFiles.contains(name)) {
        if (++removed <= 8) {
          leftovers.append(" ").append(name);
        }
        std::filesystem::remove(e.path(), ec);
      }
    }
    // and in its folders in offload folders (decision 0050): a copy made
    // after the last save, one cut short (kPartialSuffix); nothing but the
    // names the search writes there
    std::set<std::filesystem::path> offloadDirs(offloadSeen_.begin(), offloadSeen_.end());
    for (const std::string& d : st.offloadDirs) {
      offloadDirs.insert(d);
      offloadSeen_.emplace_back(d);
      if (search_.folderUse != nullptr) {
        search_.folderUse->see(d, true);
      }
    }
    if (offloadOn_) {
      offloadDirs.insert(offloadPlace_);
    }
    for (const std::filesystem::path& d : offloadDirs) {
      for (const auto& e : std::filesystem::directory_iterator(d, ec)) {
        const std::string name = e.path().filename().string();
        if (isOffloadName(name) && opened.find(e.path().string()) == opened.end()) {
          if (++removed <= 8) {
            leftovers.append(" ").append(e.path().string());
          }
          std::filesystem::remove(e.path(), ec);
        }
      }
    }
    if (removed > 0) {
      tellLog(LogLevel::Debug,
              "Removed " + std::to_string(removed) + " file" + (removed == 1 ? "" : "s") +
                  " of the stopped run that state.bin does not name:" + leftovers +
                  (removed > 8 ? " …" : "") + ".");
    }
    if (!convertOlder(opened)) {
      return fail(resumeWhy_);
    }
    const auto visitedFrom = std::chrono::steady_clock::now();
    for (const Side* side : sides) {
      for (const SetPtr<Key>& set : side->visited) {
        (void)set->reload();
      }
    }
    VisitedEnd restored = restoreVisited(fwd_);
    if (restored == VisitedEnd::Whole) {
      restored = restoreVisited(bwd_);
    }
    restoreVisitedTime_ = std::chrono::steady_clock::now() - visitedFrom;
    if (restored == VisitedEnd::Stopped) {
      // (in a merge here: an older level of a search an earlier version
      // saved, or the tests' takeUpSerially)
      // The saved search stays as it is: every file state.bin names is
      // kept, the ones a merge here took out of the visited sets too
      // (`opened` holds them all); the merged sets are not among them.
      for (auto& [name, set] : opened) {
        set->keepFile();
      }
      keepKeptFiles();
      return Resumed::Stopped;
    }
    if (restored == VisitedEnd::Failed) {
      // a level that goes into them here is written there
      return fail(store_.failure == SlideOutcome::Disk
                      ? "its visited sets could not be written (the disk may be full)"
                      : "its visited sets could not be read back");
    }
    tellLog(LogLevel::Debug, "The visited sets of the saved search were read back in " +
                                 secondsText(restoreVisitedTime_) + ".");
    // chosen once the saved sets are open, so that they count as its own
    setDiskBudget();
    if (!halfBuiltHasRoom()) {
      // (left as it was found: the state's files and what was taken up of
      // the move, with its sidecar)
      for (auto& [name, set] : opened) {
        set->keepFile();
      }
      keepKeptFiles();
      return Resumed::NoRoom;
    }
    for (const std::string& line : std::exchange(keptTold_, {})) {
      tellLog(LogLevel::Info, line);
    }
    // what the state names stays whole until the first save of this run
    // (a search that only saves when it stops lets its levels go as ever)
    if (search_.autosave) {
      pin();
      // and the sets restoreVisited merged away, which the state names too
      // (those the merge beside the first move takes are pinned already)
      for (const auto& [name, set] : opened) {
        if (std::ranges::find(pinned_, set) == pinned_.end()) {
          pinned_.push_back(set);
        }
      }
    }
    // (the state as it is on the disk: takeUpSource writes it again)
    takenUp_ = std::move(st);
    return Resumed::Yes;
  }

  // The files of a search saved by an earlier version stand as they were
  // written, not compressed. They are read so, but each is written again
  // here as this version writes its files, under its own name, so that the
  // state stays true at every moment and a carry-on cut short goes on with
  // the files that are left: the smallest first, for the room each gives
  // back, several at once. One that cannot be written again (a full disk)
  // stays, read as it is. False only when a file written again could not be
  // put in its place or opened (resumeWhy_ says which).
  bool convertOlder(const std::map<std::string, SetPtr<Key>>& opened) {
    std::vector<SetPtr<Key>> older;
    std::uint64_t total = 0;
    for (const auto& [name, set] : opened) {
      if (set->older()) {
        older.push_back(set);
        total += set->bytes();
      }
    }
    if (older.empty()) {
      return true;
    }
    std::ranges::sort(older, [](const SetPtr<Key>& a, const SetPtr<Key>& b) {
      return a->bytes() != b->bytes() ? a->bytes() < b->bytes() : a->path() < b->path();
    });
    const auto began = std::chrono::steady_clock::now();
    tellLog(LogLevel::Info,
            "The saved search in " + folder_.dir.string() +
                " was written by an earlier version of the program, which did not compress "
                "its files: " +
                std::to_string(older.size()) + (older.size() == 1 ? " file" : " files") + ", " +
                bytesText(total) +
                ", are written again compressed before the search goes on. This is done "
                "once.");
    std::atomic<std::size_t> next{0};
    std::atomic<std::uint64_t> read{0};
    std::atomic<std::uint64_t> before{0};
    std::atomic<std::uint64_t> after{0};
    std::atomic<unsigned int> done{0};
    std::atomic<unsigned int> left{0};
    std::atomic<bool> full{false};
    std::atomic<bool> broken{false};
    std::mutex whyMutex;
    std::string why;
    pool_->run(threads_, [&](unsigned int th) {
      auto told = std::chrono::steady_clock::now();
      for (;;) {
        const std::size_t i = next.fetch_add(1, std::memory_order_relaxed);
        if (i >= older.size()) {
          return;
        }
        const SetPtr<Key>& set = older[i];
        if (full.load(std::memory_order_relaxed) || broken.load(std::memory_order_relaxed) ||
            search_.stop.stopRequested()) {
          left.fetch_add(1, std::memory_order_relaxed);
          continue;
        }
        const std::filesystem::path path = set->path();
        const std::uint64_t was = set->bytes();
        std::filesystem::path fresh = path;
        fresh += ".new";
        std::uint64_t counted = 0;
        Set made;
        const bool written =
            made.create(fresh, store_.fileOptions()) &&
            made.appendOlder(*set,
                             [&](std::uint64_t bytes) {
                               counted += bytes;
                               const std::uint64_t now =
                                   read.fetch_add(bytes, std::memory_order_relaxed) + bytes;
                               // one thread tells how far it is, now and then
                               if (th == 0 && std::chrono::steady_clock::now() - told >
                                                  std::chrono::seconds(30)) {
                                 told = std::chrono::steady_clock::now();
                                 tellLog(LogLevel::Info,
                                         "Written again compressed: " + bytesText(now) + " of " +
                                             bytesText(total) + " of the saved search's files.");
                               }
                               return !search_.stop.stopRequested() &&
                                      !broken.load(std::memory_order_relaxed);
                             }) &&
            made.finish();
        if (!written) {
          // stopped, or the disk is full: the file stays as it was
          made.remove();
          read.fetch_sub(counted, std::memory_order_relaxed);
          left.fetch_add(1, std::memory_order_relaxed);
          if (!search_.stop.stopRequested()) {
            full.store(true, std::memory_order_relaxed);
          }
          continue;
        }
        const std::uint64_t bytes = made.bytes();
        // both files closed, then the new one under the old one's name
        made.keepFile();
        set->keepFile();
        std::error_code ec;
        std::filesystem::rename(fresh, path, ec);
        const bool placed = !ec;
        if (!placed) {
          std::filesystem::remove(fresh, ec);
        }
        if (!set->open(path)) {
          const std::lock_guard<std::mutex> lock(whyMutex);
          why = path.filename().string() + " could not be opened after it was written again";
          broken.store(true, std::memory_order_relaxed);
          continue;
        }
        store_.refresh(set);
        if (placed) {
          before.fetch_add(was, std::memory_order_relaxed);
          after.fetch_add(bytes, std::memory_order_relaxed);
          done.fetch_add(1, std::memory_order_relaxed);
        } else {
          left.fetch_add(1, std::memory_order_relaxed);
          full.store(true, std::memory_order_relaxed);
        }
      }
    });
    if (broken.load()) {
      resumeWhy_ = why;
      return false;
    }
    search_.convertedFiles = done.load();
    search_.unconvertedFiles = left.load();
    if (done.load() > 0) {
      tellLog(LogLevel::Info,
              "Written again compressed: " + std::to_string(done.load()) +
                  (done.load() == 1 ? " file" : " files") + " of the saved search, " +
                  bytesText(before.load()) + " before and " + bytesText(after.load()) +
                  " now, in " + secondsText(std::chrono::steady_clock::now() - began) + ".");
    }
    if (left.load() > 0) {
      tellLog(search_.stop.stopRequested() ? LogLevel::Info : LogLevel::Warning,
              std::to_string(left.load()) + (left.load() == 1 ? " file" : " files") +
                  " of the saved search " + (left.load() == 1 ? "stays" : "stay") +
                  " as the earlier version wrote " + (left.load() == 1 ? "it" : "them") +
                  (search_.stop.stopRequested()
                       ? ": the search was stopped. The next carry-on goes on with them."
                       : ": there was no room on the disk to write " +
                             std::string(left.load() == 1 ? "it" : "them") +
                             " again. The search reads them as they are."));
    }
    return true;
  }

  // The visited sets of a search carried on are to hold every level older
  // than the two newest (ageOut), but a search saved between two levels
  // had one still waiting to go in, which the state does not name, and the
  // searches saved before the start went in lack that. A level is in whole
  // or not at all, and no two levels share an arrangement, so each kept
  // level is looked for by its first arrangement and is to go in when it is
  // not there: without it the one-way moves that lead into it would be
  // searched all over again.
  //
  // The newest of an end's levels not there is handed back as the end's
  // level to merge in next (Side::pending): it goes in beside the first
  // move's expansion, as it would have in the run that stopped, and as
  // every level does while the search runs (loop), so that taking a saved
  // search up does not wait for that merge, minutes deep in a search. A
  // pause in that move cuts it as it cuts any other, and the level waits
  // again. The sets are read only once the expansion is whole (step's
  // merges), by which time the merge beside it is. Where more levels are
  // not there (a search saved by an earlier version, whose start never
  // went in) the older ones go in here, one after another, before anything
  // is searched, in the order they would have gone in, so the sets come to
  // be the same. SlideSearch::takeUpSerially puts the newest in here too.
  //
  // The merges here are insertVisited's and hear the stop token as they do
  // while the search runs: Stopped leaves the sets valid, with the levels
  // put back so far, and the caller leaves the saved search as it is.
  VisitedEnd restoreVisited(Side& side) {
    // (a window of levels has no visited sets: its levels are looked in
    // as they are)
    if (!s_.nested || window_ != 0) {
      return VisitedEnd::Whole;
    }
    // the last level found missing so far: it goes in once a newer one is
    // found missing too, else beside the first move
    SetPtr<Key> waiting;
    for (const auto& [level, set] : side.stored) {
      // (a level moved to the offload folder was in the visited sets before
      // it went: decision 0050)
      if (level + 2 > side.depth || set->size() == 0 || store_.away(*set)) {
        continue;
      }
      if (!set->reload()) {
        return VisitedEnd::Failed;
      }
      const Key first = set->firstKey(0);
      char found = 0;
      for (const SetPtr<Key>& in : side.visited) {
        typename Set::Reader reader(*in, std::size_t{1} << 12);
        if (!in->reload() || !reader.ok() || !in->find(&first, 1, &found, reader)) {
          return VisitedEnd::Failed;
        }
      }
      if (found == 0) {
        if (waiting) {
          if (const VisitedEnd end = insertVisited(waiting, side.visited);
              end != VisitedEnd::Whole) {
            return end;
          }
        }
        waiting = set;
      } else if (set.use_count() == 1) {
        // only kept for tracing the path back: no index till then
        set->release();
        store_.refresh(set);
      }
    }
    if (waiting && search_.takeUpSerially) {
      return insertVisited(waiting, side.visited);
    }
    side.pending = std::move(waiting);
    return VisitedEnd::Whole;
  }

  // Every set the search stands on, by reference: those of its two ends,
  // and (with `kept`) what it holds of a level a pause cut short.
  template <class F>
  void forEachLiveSet(F f, bool kept = true) {
    for (Side* side : {&fwd_, &bwd_}) {
      f(side->prev);
      f(side->cur);
      for (auto& [level, set] : side->stored) {
        f(set);
      }
      for (SetPtr<Key>& set : side->visited) {
        f(set);
      }
      for (auto& [level, set] : side->wall) {
        f(set);
      }
    }
    if (levelKept_ && kept) {
      for (SetPtr<Key>& set : levelKept_->parts) {
        f(set);
      }
      if (levelKept_->blocks) {
        for (SetPtr<Key>& set : levelKept_->blocks->runs) {
          f(set);
        }
        for (SetPtr<Key>& set : levelKept_->blocks->oneWay) {
          f(set);
        }
      }
    }
  }

  // Writes the search's state to its folder, every set a file; false when
  // it cannot be.
  // `told`, when set, hears what the save writes (a stopped search's);
  // with `asPhase`, the search's phase does (an autosave between levels).
  bool saveState(SlideStopProgress* told = nullptr, bool asPhase = false) {
    if (!folder_.open()) {
      return false;
    }
    const auto began = std::chrono::steady_clock::now();
    SlidePhaseProgress* phase = asPhase && told == nullptr ? search_.phase : nullptr;
    if (told != nullptr || phase != nullptr) {
      // what is still in memory, each set once
      std::uint64_t total = 0;
      std::set<const Set*> seen;
      forEachLiveSet([&](SetPtr<Key>& set) {
        if (set && set->inMemory() && seen.insert(set.get()).second) {
          total += set->bytes();
        }
      });
      if (told != nullptr) {
        told->doneBytes.store(0, std::memory_order_relaxed);
        told->totalBytes.store(total, std::memory_order_relaxed);
        told->saving.store(true, std::memory_order_release);
      } else {
        phase->begin(SlidePhase::Saving, total);
      }
    }
    std::atomic<std::uint64_t>* counter = told != nullptr    ? &told->doneBytes
                                          : phase != nullptr ? &phase->done
                                                             : nullptr;
    bool ok = true;
    std::map<const Set*, SetPtr<Key>> written;
    forEachLiveSet([&](SetPtr<Key>& set) {
      if (!ok || !set) {
        return;
      }
      // a set shared between lists (a level kept and merged) is written once
      const auto it = written.find(set.get());
      if (it != written.end()) {
        set = it->second;
        return;
      }
      const Set* was = set.get();
      ok = store_.toFile(set, counter);
      written.emplace(was, set);
    });
    if (!ok) {
      return false;
    }
    SavedSearch st;
    st.problemKey = problemKey_;
    st.searchKey = searchKey_;
    st.visited = visited_;
    st.carriedVisited = carriedVisited_;
    st.oneWayRepeats = search_.oneWayRepeats;
    st.interval = interval_;
    st.fileNumber = store_.fileNumber;
    st.nested = s_.nested;
    st.bidirectional = bidirectional_;
    st.window = window_;
    st.windowEdgeRepeats = search_.windowEdgeRepeats;
    st.source = source_;
    auto nameOf = [](const SetPtr<Key>& set) {
      return set ? set->path().filename().string() : std::string();
    };
    // where a level is: one moved to the offload folder by its folder
    // there (decisions 0050, 0054), 0 for the search's own
    const auto atOf = [&](const SetPtr<Key>& set) {
      if (!set || !store_.away(*set)) {
        return std::uint32_t{0};
      }
      const std::string dir = set->path().parent_path().string();
      const auto it = std::ranges::find(st.offloadDirs, dir);
      const auto at = static_cast<std::uint32_t>(it - st.offloadDirs.begin()) + 1;
      if (it == st.offloadDirs.end()) {
        st.offloadDirs.push_back(dir);
      }
      return at;
    };
    Side* sides[2] = {&fwd_, &bwd_};
    for (int i = 0; i < 2; i++) {
      st.side[i].depth = sides[i]->depth;
      st.side[i].prev = nameOf(sides[i]->prev);
      st.side[i].cur = nameOf(sides[i]->cur);
      st.side[i].prevAt = atOf(sides[i]->prev);
      st.side[i].curAt = atOf(sides[i]->cur);
      for (const auto& [level, set] : sides[i]->stored) {
        st.side[i].stored.emplace_back(level, nameOf(set));
        st.side[i].storedAt.push_back(atOf(set));
      }
      st.side[i].carriedFrom = sides[i]->carriedFrom;
      for (const auto& [level, set] : sides[i]->wall) {
        st.side[i].wall.emplace_back(level, nameOf(set));
      }
    }
    for (const SetPtr<Key>& set : fwd_.visited) {
      st.visitedSets.push_back(nameOf(set));
    }
    for (const SetPtr<Key>& set : bwd_.visited) {
      st.goalVisitedSets.push_back(nameOf(set));
    }
    if (!asPhase) {
      tellKeptSave(SlideKeptStep::Filed);
    }
    if (!writeState(folder_.dir, st)) {
      tellLog(LogLevel::Debug, "The search's state could not be written in " + folder_.dir.string() + ".");
      return false;
    }
    tellLog(LogLevel::Debug, "Saved the search's state in " + folder_.dir.string() + " (" +
                                 secondsText(std::chrono::steady_clock::now() - began) + ", " +
                                 folderText(folder_.dir) + "): " + savedText(st) + ".");
    pin();
    // the files of levels moved since the last save: no state names them now
    offloadUnlink();
    offloadSweep();
    // This save is whole on the disk. Where it says that the search no
    // longer needs the saved search it was made from, that one goes now,
    // and the state is written again saying nothing is left to delete.
    if (sourceDue() && freeSource(st)) {
      doneWith(st);
    }
    return true;
  }

  // For the tests (SlideSearch::onKeptSave): a step of the stop's save, told
  // while it holds work of the level cut short.
  void tellKeptSave(SlideKeptStep step) {
    if (levelKept_ && search_.onKeptSave) {
      search_.onKeptSave(step);
    }
  }

  // The blocks done of the pass a pause halted (LevelKept::blocks), in the
  // hands of the stop's save, the state written and every run of theirs a
  // file by now (saveState writes every live set, and numbers the state's
  // files after them): told (SlideSearch::blocksKept, onBlocksKept), before
  // the sidecar names them (saveKept). A run that is no file of the
  // search's folder cannot be named: the blocks go then, and with them what
  // was kept of a level halted in its first pass, which holds nothing else.
  void saveBlocks() {
    if (!levelKept_ || !levelKept_->blocks) {
      return;
    }
    LevelKept& k = *levelKept_;
    const BlocksKept& b = *levelKept_->blocks;
    SlideBlocksKept told;
    told.end = k.goalEnd ? 1 : 0;
    told.depth = k.depth;
    told.pass = k.nextPass;
    told.passes = k.passes;
    told.blocks = b.watermark;
    told.ofBlocks = b.of;
    told.keys = b.keys;
    if (b.next) {
      appendKeyWords(*b.next, told.next);
    }
    told.runs = b.runs.size();
    told.oneWayRuns = b.oneWay.size();
    told.flushBytes = b.flushBytes;
    told.flushMs = b.flushMs;
    bool files = true;
    for (const bool one : {false, true}) {
      for (const SetPtr<Key>& run : one ? b.oneWay : b.runs) {
        files = files && !run->inMemory() && !store_.away(*run);
        (one ? told.oneWayKeys : told.runKeys) += run->size();
        (one ? told.oneWayFiles : told.runFiles).push_back(run->path().string());
        told.fileBytes += run->bytes();
      }
    }
    if (!files) {
      // (a sidecar taken up names them: it goes before they do; and the
      // user was told the work is kept: the stop's lines said so)
      forgetSidecar();
      tellUnkept("a file of it is not in the search's folder", k.nextPass != 0);
      k.blocks.reset();
      if (k.nextPass == 0) {
        levelKept_.reset();
      }
      return;
    }
    tellLog(LogLevel::Debug,
            "The pause halted the " + std::string(k.goalEnd ? "goal" : "start") + " end's level " +
                std::to_string(k.depth + 1) + " in pass " + std::to_string(k.nextPass + 1) +
                " of " + std::to_string(k.passes) + " after " + std::to_string(b.watermark) +
                " of its " + std::to_string(b.of) + " blocks: what they reached is " +
                std::to_string(told.runs + told.oneWayRuns) + " runs, " +
                bytesText(told.fileBytes) + " (the last of them written from " +
                bytesText(b.flushBytes) + " of keys in " +
                secondsText(std::chrono::milliseconds(b.flushMs)) + ").");
    search_.blocksKept = told;
    if (search_.onBlocksKept) {
      search_.onBlocksKept(told);
    }
  }

  // What a pause kept of the level it cut short, `k` (levelKept_), written
  // beside the state the stop's save just wrote (kPartsFile): the passes
  // done and the blocks done of the pass halted, their parts and runs files
  // by then (saveState writes every live set), named in it with the first
  // arrangement not expanded. False when there is nothing to keep (no pass
  // done and no arrangement expanded) or it cannot be written, nothing of
  // it then left behind, and the log told that the work is not kept after
  // all (tellUnkept). What the next run takes up (takeUpKept).
  bool saveKept(const LevelKept& k) {
    if (k.nextPass == 0 && (!k.blocks || k.blocks->keys == 0)) {
      return false;
    }
    // (the user was told the work is kept: the stop's lines said so)
    const auto unkept = [&](const std::string& why) {
      tellUnkept(why);
      return false;
    };
    const char* const notInFolder = "a file of it is not in the search's folder";
    const Side& side = k.goalEnd ? bwd_ : fwd_;
    SavedParts p;
    p.problemKey = problemKey_;
    p.searchKey = searchKey_;
    p.keyWords = kKeyWords<Key>;
    p.end = k.goalEnd ? 1 : 0;
    p.depth = k.depth;
    p.otherDepth = (k.goalEnd ? fwd_ : bwd_).depth;
    p.passes = k.passes;
    p.nextPass = k.nextPass;
    for (const Key& cut : k.cuts) {
      appendKeyWords(cut, p.cuts);
    }
    // (each a file of the search's own folder, by its name there)
    const auto name = [&](const std::vector<SetPtr<Key>>& sets,
                          std::vector<std::pair<std::string, std::uint64_t>>& into,
                          std::uint64_t& bytes) {
      for (const SetPtr<Key>& set : sets) {
        if (set->inMemory() || store_.away(*set)) {
          return false;
        }
        into.emplace_back(set->path().filename().string(), set->size());
        bytes += set->bytes();
      }
      return true;
    };
    std::uint64_t bytes = 0;
    std::uint64_t runBytes = 0;
    if (!name(k.parts, p.parts, bytes)) {
      return unkept(notInFolder);
    }
    p.passSizes = k.passSizes;
    p.counted = k.counted;
    p.oneWayReached = k.oneWayReached;
    p.oneWayNew = k.oneWayNew;
    p.edgeRepeats = k.edgeRepeats;
    if (k.first) {
      appendKeyWords(*k.first, p.met);
    }
    if (k.blocks) {
      SavedBlocks b;
      b.done = k.blocks->watermark;
      b.of = k.blocks->of;
      b.keys = k.blocks->keys;
      if (k.blocks->next) {
        appendKeyWords(*k.blocks->next, b.next);
      }
      b.flushBytes = k.blocks->flushBytes;
      if (!name(k.blocks->runs, b.runs, runBytes) || !name(k.blocks->oneWay, b.oneWay, runBytes)) {
        return unkept(notInFolder);
      }
      p.blocks = std::move(b);
    }
    std::error_code ec;
    if (!side.cur || side.cur->inMemory() || store_.away(*side.cur)) {
      return unkept("the level it is of is not a file in the search's folder");
    }
    p.cur = side.cur->path().filename().string();
    p.curBytes = std::filesystem::file_size(side.cur->path(), ec);
    p.curKeys = side.cur->size();
    if (ec || !writeSavedParts(folder_.dir, p)) {
      std::filesystem::remove(folder_.dir / kPartsFile, ec);
      return unkept(std::string(kPartsFile) + " could not be written beside the search's state");
    }
    search_.partsKept = k.nextPass;
    if (k.blocks && search_.blocksKept) {
      search_.blocksKept->saved = true;
    }
    const std::string level = "The " + std::string(k.goalEnd ? "goal" : "start") +
                              " end's level " + std::to_string(k.depth + 1);
    if (k.nextPass != 0) {
      tellLog(LogLevel::Info,
              level + ", made in " + std::to_string(k.passes) +
                  " parts, is kept as far as its first " + std::to_string(k.nextPass) +
                  (k.nextPass == 1 ? " pass" : " passes") + " went (" +
                  std::to_string(k.parts.size()) + (k.parts.size() == 1 ? " file, " : " files, ") +
                  bytesText(bytes) + "): carried on, the search goes on with its pass " +
                  std::to_string(k.nextPass + 1) + ".");
    }
    if (p.blocks) {
      const std::size_t runs = p.blocks->runs.size() + p.blocks->oneWay.size();
      tellLog(LogLevel::Info,
              level + " is kept as far as it was expanded: " + std::to_string(p.blocks->keys) +
                  " of its " + std::to_string(p.curKeys) + " arrangements" +
                  (k.passes > 1 ? " in pass " + std::to_string(k.nextPass + 1) + " of " +
                                      std::to_string(k.passes)
                                : std::string()) +
                  " (" + std::to_string(runs) + (runs == 1 ? " file, " : " files, ") +
                  bytesText(runBytes) + "): carried on, the search goes on with the rest.");
    }
    return true;
  }

  // What was taken up of a level cut short (takeUpKept) let go of, its
  // files left where they are with their sidecar: a saved search that is
  // not carried on in this run is kept as it was found.
  void keepKeptFiles() {
    if (levelKept_) {
      std::vector<std::vector<SetPtr<Key>>*> lists = {&levelKept_->parts};
      if (levelKept_->blocks) {
        lists.push_back(&levelKept_->blocks->runs);
        lists.push_back(&levelKept_->blocks->oneWay);
      }
      for (std::vector<SetPtr<Key>>* list : lists) {
        for (SetPtr<Key>& set : *list) {
          set->keepFile();
        }
      }
      levelKept_.reset();
      // (its sidecar stays with them)
      sidecarThere_ = false;
    }
  }

  // The sidecar of what was taken up of a level cut short (takeUpKept)
  // taken off the disk, where it is still there: before any file it names
  // is let go of or merged away, so that a sidecar on the disk only ever
  // names files that are whole and as they were written. A run killed from
  // here on leaves those files for leftovers, and the level is made again.
  void forgetSidecar() {
    if (std::exchange(sidecarThere_, false)) {
      removeSavedParts(folder_.dir);
    }
  }

  // What is held of a level cut short let go of, its files with it (the
  // sets delete them as they go), the sidecar that names them first.
  void dropKept() {
    forgetSidecar();
    levelKept_.reset();
  }

  // The stop's save told to keep nothing of the move it cut short
  // (SlideSearch::dropKept): what it holds of it goes, as the save's
  // fallback lets it go (told to the tests as that is, before it goes),
  // and the log says so.
  void dropAsKept() {
    tellDropAsked();
    tellKeptSave(SlideKeptStep::Unsaved);
    dropKept();
    if (search_.stopProgress != nullptr) {
      search_.stopProgress->move.store(0, std::memory_order_relaxed);
    }
  }

  // The log's line for the work of the move under way dropped, as the stop
  // was told to (SlideSearch::dropKept): before the flush, during it, or
  // after the save.
  void tellDropAsked() {
    tellLog(LogLevel::Info, "The work of move " + std::to_string(movesMade() + 1) +
                                " is dropped, as asked: the search is saved at its last whole "
                                "move, and that move is made again when it is carried on.");
  }

  // The log's line for work of the move under way that a pause was to keep
  // and could not, for `why`: a Warning, the user having been told that the
  // work is kept (the stop's lines said so: SlideMoveTell::keeping,
  // SlideStopProgress::move). All of the move's work; or, with `rest`, only
  // the newest of it, the passes done or what was taken up of the move
  // staying kept.
  void tellUnkept(const std::string& why, bool rest = false) {
    const std::string move = "move " + std::to_string(movesMade() + 1);
    tellLog(LogLevel::Warning,
            rest ? "Some of the work of " + move + " could not be kept (" + why +
                       "): the search is saved with the rest of it, and goes on from there when "
                       "it is carried on."
                 : "The work of " + move + " could not be kept (" + why +
                       "): the search is saved at its last whole move, and that move is made "
                       "again when it is carried on.");
  }

  // The log's line for the work a pause kept of a move lost in the run that
  // went on from it: the move did not come to its end (a write that failed,
  // or a stop as the goal's first move was looked for), and what was taken
  // up went with it (step). A Warning: the user was told that work is kept.
  void tellKeptGone() {
    tellLog(LogLevel::Warning,
            "The work a pause kept of move " + std::to_string(movesMade() + 1) +
                " is gone: the move went on from it and did not come to its end, and is made "
                "again from its start when the search is carried on.");
  }

  // For the tests (SlideSearch::onKeptTakeUp): a step of a level going on
  // from what a pause kept of it.
  void tellKeptTakeUp(SlideTakeUpStep step) {
    if (sidecarThere_ && search_.onKeptTakeUp) {
      search_.onKeptTakeUp(step);
    }
  }

  // What a pause kept of the level it cut short (kPartsFile: the passes
  // done, and the blocks done of the pass halted), read and taken up into
  // levelKept_ where it is of the level the state `st` names for its end,
  // as it is (its file, bytes and arrangements; the other end as deep as
  // it was), in this search's keys, and every file it names is whole, of
  // as many arrangements as it says, and none of the state's; the files
  // and the sidecar are then named in `keep`, for the leftover sweep to
  // leave. Anything else is dropped whole, told (a Warning), and swept as
  // a leftover with every file it names: the level is made again from its
  // first pass. Called once the state's sets are open (`opened`) and the
  // file numbers are the state's: a file numbered at or after them moves
  // them on.
  //
  // The sidecar itself is left where it is (sidecarThere_): it names files
  // that stay as they are until the level goes on and its merges take them
  // (step, forgetSidecar), so a run killed before then leaves the folder as
  // the pause left it, and the next takes the same work up.
  void takeUpKept(const SavedSearch& st, const std::map<std::string, SetPtr<Key>>& opened,
                  std::set<std::string>& keep) {
    std::error_code ec;
    if (!std::filesystem::exists(folder_.dir / kPartsFile, ec)) {
      return;
    }
    if (search_.dropHalfBuilt) {
      // Dropped as asked (SlideSettings::dropHalfBuilt): the sidecar first,
      // so that none is left naming files that are gone; the files it named
      // are leftovers of the sweep that follows.
      const std::uint64_t bytes = savedPartsBytes(folder_.dir);
      removeSavedParts(folder_.dir);
      tellLog(LogLevel::Info,
              "The work a pause kept of move " +
                  std::to_string(std::uint64_t{st.side[0].depth} + st.side[1].depth + 1) + " (" +
                  bytesText(bytes) + ") is dropped, as asked: that move is made again from its "
                                     "start.");
      return;
    }
    SavedParts p;
    const auto drop = [&](const std::string& why) {
      tellLog(LogLevel::Warning, "What a pause kept of the level it cut short, in " +
                                     std::string(kPartsFile) + ", is not taken up (" + why +
                                     "): the level is made again from its first pass.");
    };
    if (!readSavedParts(folder_.dir, p)) {
      drop("the file could not be read, or is not this version's");
      return;
    }
    if (p.problemKey != problemKey_ || p.searchKey != searchKey_ || p.keyWords != kKeyWords<Key>) {
      drop("it is another search's");
      return;
    }
    // (an earlier version's files are written again first: convertOlder)
    if (std::ranges::any_of(opened, [](const auto& e) { return e.second->older(); })) {
      drop("the saved search's files are an earlier version's, written again first");
      return;
    }
    if (p.end == 1 && !st.bidirectional) {
      drop("the search goes from the start alone");
      return;
    }
    const Side& side = p.end == 0 ? fwd_ : bwd_;
    const SavedSide& saved = st.side[p.end];
    const std::uintmax_t curBytes = std::filesystem::file_size(folder_.dir / p.cur, ec);
    // (passes done are never kept of an end's first level after a carry;
    // the blocks of its first pass are)
    if (p.depth != saved.depth || p.cur != saved.cur || saved.curAt != 0 || !side.cur ||
        side.cur->size() != p.curKeys || ec || curBytes != p.curBytes ||
        (atCut(side) && p.nextPass != 0) ||
        (p.otherDepth && *p.otherDepth != st.side[1 - p.end].depth)) {
      drop("it is not of the level the saved state names");
      return;
    }
    std::vector<Key> cuts;
    for (std::size_t at = 0; at < p.cuts.size(); at += kKeyWords<Key>) {
      cuts.push_back(keyFromWords<Key>(&p.cuts[at]));
      if (cuts.size() > 1 && !(cuts[cuts.size() - 2] < cuts.back())) {
        drop("the keys its passes were cut at do not rise");
        return;
      }
    }
    // The files it names, each a set opened whole. (A set opened owns its
    // file: one let go, what was kept dropped, deletes it, as the sweep
    // would.)
    std::set<std::string> names;
    unsigned int numbers = store_.fileNumber;
    const auto open = [&](const std::vector<std::pair<std::string, std::uint64_t>>& files,
                          bool mayBeEmpty, std::vector<SetPtr<Key>>& sets) {
      for (const auto& [name, keys] : files) {
        // (a name the store gives: NNNNNN.keys, numbered as it was made)
        const std::filesystem::path file(name);
        const std::string stem = file.stem().string();
        unsigned int number = 0;
        const auto [end, err] = std::from_chars(stem.data(), stem.data() + stem.size(), number);
        if (err != std::errc() || end != stem.data() + stem.size() || stem.empty() ||
            file.filename() != file || file.extension() != ".keys" || opened.contains(name) ||
            !names.insert(name).second) {
          drop(name + " is not a file of its own");
          return false;
        }
        auto set = std::make_shared<Set>();
        if (!set->open(folder_.dir / file) || set->size() != keys || set->older() ||
            (keys == 0 && !mayBeEmpty)) {
          drop(name + " is not whole");
          return false;
        }
        numbers = std::max(numbers, number + 1);
        sets.push_back(std::move(set));
      }
      return true;
    };
    std::vector<SetPtr<Key>> parts;
    if (!open(p.parts, true, parts)) {
      return;
    }
    std::optional<BlocksKept> blocks;
    if (p.blocks) {
      const SavedBlocks& b = *p.blocks;
      // The arrangements expanded are those of the level before `next`: as
      // many as it says (all of them where there is no `next`), which in
      // the first pass are the ones counted; `next` is an arrangement of
      // the level, as far into it as that many can lie, a block holding
      // from one to kBlockKeys of them.
      bool fits = b.keys <= p.curKeys && b.next.empty() == (b.keys == p.curKeys) &&
                  (b.keys != 0 || (b.runs.empty() && b.oneWay.empty())) &&
                  (p.nextPass != 0 ? p.counted == p.curKeys : p.counted == b.keys);
      BlocksKept kept{.watermark = static_cast<std::size_t>(b.done),
                      .of = static_cast<std::size_t>(b.of),
                      .keys = b.keys,
                      .flushBytes = b.flushBytes};
      if (fits && !b.next.empty()) {
        // (the level's index is in memory: resume opened it)
        const Key next = keyFromWords<Key>(b.next.data());
        const std::size_t block =
            side.cur->reload() ? blockFrom(*side.cur, next) : side.cur->blocks();
        std::vector<Key> in;
        typename Set::Reader reader(*side.cur);
        fits = block < side.cur->blocks() && reader.block(block, in);
        const auto at = std::ranges::lower_bound(in, next);
        fits = fits && at != in.end() && *at == next;
        if (fits) {
          const auto before = static_cast<std::uint64_t>(at - in.begin());
          fits = b.keys >= block + before &&
                 b.keys <= static_cast<std::uint64_t>(block) * levels::kBlockKeys + before;
        }
        kept.next = next;
      }
      if (!fits) {
        drop("what it says of the pass the pause halted is not of the level");
        return;
      }
      if (!open(b.runs, false, kept.runs) || !open(b.oneWay, false, kept.oneWay)) {
        return;
      }
      blocks = std::move(kept);
    } else if (p.otherDepth && p.counted != p.curKeys) {
      // (of this version: the first pass, done, counted the level)
      drop("its first pass did not count the level");
      return;
    }
    for (const std::vector<SetPtr<Key>>* sets :
         {&parts, blocks ? &blocks->runs : nullptr, blocks ? &blocks->oneWay : nullptr}) {
      for (std::size_t i = 0; sets != nullptr && i < sets->size(); i++) {
        store_.adopt((*sets)[i]);
        keep.insert((*sets)[i]->path().filename().string());
      }
    }
    store_.fileNumber = numbers;
    keep.insert(std::string(kPartsFile));
    LevelKept kept{.goalEnd = p.end == 1,
                   .depth = p.depth,
                   .passes = p.passes,
                   .nextPass = p.nextPass,
                   .cuts = std::move(cuts),
                   .parts = std::move(parts),
                   .passSizes = std::move(p.passSizes),
                   .counted = p.counted,
                   .oneWayReached = p.oneWayReached,
                   .oneWayNew = p.oneWayNew,
                   .edgeRepeats = p.edgeRepeats,
                   .blocks = std::move(blocks)};
    if (!p.met.empty()) {
      kept.first = keyFromWords<Key>(p.met.data());
    }
    search_.partsTakenUp = p.nextPass;
    const std::string level = "The " + std::string(p.end == 1 ? "goal" : "start") +
                              " end's level " + std::to_string(p.depth + 1);
    // (told once the move has the room to go on: halfBuiltHasRoom)
    keptTold_.clear();
    if (p.nextPass != 0) {
      keptTold_.push_back(
              level + ", made in " + std::to_string(p.passes) + " parts, goes on with its pass " +
                  std::to_string(p.nextPass + 1) + ": the parts its first " +
                  std::to_string(p.nextPass) + (p.nextPass == 1 ? " pass" : " passes") +
                  " made before the pause are kept (" + std::to_string(kept.parts.size()) +
                  (kept.parts.size() == 1 ? " file)." : " files)."));
    }
    // (a pause that halted a later pass before it expanded anything kept
    // the passes done alone: told above)
    if (kept.blocks && kept.blocks->keys != 0) {
      const std::size_t runs = kept.blocks->runs.size() + kept.blocks->oneWay.size();
      keptTold_.push_back(
              level + " goes on where the pause left its expansion: " +
                  std::to_string(kept.blocks->keys) + " of its " + std::to_string(p.curKeys) +
                  " arrangements" +
                  (p.passes > 1 ? " of pass " + std::to_string(p.nextPass + 1) + " of " +
                                      std::to_string(p.passes)
                                : std::string()) +
                  " were expanded before it, and what they reached is kept (" +
                  std::to_string(runs) + (runs == 1 ? " file)." : " files)."));
    }
    levelKept_ = std::move(kept);
    sidecarThere_ = true;
  }

  // The key the search keeps the arrangement of a saved meeting by (the
  // copies of a piece as one); nothing when a piece is at a place its
  // tables do not know or have no code for, or two pieces lie on one
  // another (no arrangement, and nothing encode may be given).
  [[nodiscard]] std::optional<Key> keyOfSaved(const SlideState& at) const {
    std::vector<int> rows(s_.n);
    std::vector<std::uint64_t> covered(s_.words, 0);
    for (unsigned int i = 0; i < s_.n; i++) {
      const PosTable& table = s_.t[i];
      const Place& place = at.places[i];
      rows[i] = table.at(place.x, place.y, place.z);
      if (rows[i] < 0) {
        return std::nullopt;
      }
      const auto row = static_cast<std::size_t>(rows[i]);
      if (row >= table.code.size() || table.code[row] < 0) {
        return std::nullopt;
      }
      const std::uint64_t* cells = &table.mask[row * s_.words];
      for (std::size_t w = 0; w < s_.words; w++) {
        if ((covered[w] & cells[w]) != 0) {
          return std::nullopt;
        }
        covered[w] |= cells[w];
      }
    }
    // (a ranked key also needs every piece at a stop, and the arrangement
    // one its cell model tells)
    if (s_.ranked) {
      return s_.rankOf(rows.data());
    }
    return s_.canon(s_.encode(rows.data()));
  }

  // Whether two arrangements have every piece at the same place, turned
  // the same way.
  [[nodiscard]] static bool samePlaces(const SlideState& a, const SlideState& b) {
    return std::ranges::equal(a.places, b.places, [](const Place& p, const Place& q) {
      return p.x == q.x && p.y == q.y && p.z == q.z && p.trans == q.trans;
    });
  }

  // The meeting of the two ends at the arrangement `at`, as the search
  // tells it: the pieces' places, the depths, and which pieces it keeps as
  // one (the copies of a piece, SlideSpace::copies).
  [[nodiscard]] SlideMeeting meetingAt(const SlideState& at) const {
    SlideMeeting meeting;
    meeting.board = State(s_.n);
    meeting.alike.resize(s_.n);
    for (unsigned int i = 0; i < s_.n; i++) {
      const Place& place = at.places[i];
      meeting.board.set(i, place.x, place.y, place.z, place.trans);
      meeting.alike[i] = i;
    }
    for (const std::vector<unsigned int>& group : s_.copies) {
      for (const unsigned int i : group) {
        meeting.alike[i] = group[0];
      }
    }
    meeting.fromStart = fwd_.depth;
    meeting.fromGoal = bwd_.depth;
    meeting.relaxed = s_.relaxed;
    meeting.carriedFrom = {fwd_.carriedFrom, bwd_.carriedFrom};
    return meeting;
  }

  // Whether this search was carried on as the relaxed puzzle's from a saved
  // search that keeps every level (Side::carriedFrom).
  [[nodiscard]] bool carried() const { return fwd_.carriedFrom != 0 || bwd_.carriedFrom != 0; }

  // A search carried on so, taken up: told (SlideSearch::carriedFrom,
  // carriedVisited).
  void tellCarried() {
    if (carried()) {
      search_.carriedFrom = {fwd_.carriedFrom, bwd_.carriedFrom};
      search_.carriedVisited = carriedVisited_;
      if (search_.carry != nullptr) {
        search_.carry->from[0].store(fwd_.carriedFrom, std::memory_order_relaxed);
        search_.carry->from[1].store(bwd_.carriedFrom, std::memory_order_relaxed);
      }
    }
  }

  // The arrangements visited, for the log: of a search carried on as the
  // relaxed puzzle's, a sum of two kinds, told as such.
  [[nodiscard]] std::string visitedText() const {
    std::string t = std::to_string(visited_.load()) + " arrangements visited";
    if (carried()) {
      t.append(" (")
          .append(std::to_string(carriedVisited_))
          .append(" of them before move ")
          .append(std::to_string(std::uint64_t{fwd_.carriedFrom} + bwd_.carriedFrom))
          .append(", with every stop told apart)");
    }
    return t;
  }

  // The search's state once its two ends have met (SlideOutcome::Met): the
  // meeting, written in place of the state that names its levels, so that
  // a search of the same start takes the meeting up and goes straight to
  // the halves of the path. The levels are of no use any more: they go
  // here, their files with them, and leave the disk to the halves.
  //
  // A state that cannot be written never costs the last good save (decision
  // 0040): the files the last save while the search ran named are all still
  // there (pinned_), state.bin among them as it was, and the search is left
  // as that save has it (SlideMeeting::lastSave), as a search that ends
  // badly is (run). The halves are searched all the same; a run after a
  // stop carries that save on, meets again and saves the meeting then, and
  // joinHalves deletes the folder once the path is whole. With no such save
  // nothing is kept (the folder goes), and a run after this one searches
  // from the first move again.
  void saveMeeting() {
    if (!search_.meeting) {
      return;
    }
    const auto unsaved = [this] {
      const bool lastSave = !pinned_.empty() && !folder_.dir.empty();
      if (lastSave) {
        folder_.keep = true;
        // the files stay: the sets must not delete them as they go
        for (SetPtr<Key>& set : pinned_) {
          set->keepFile();
        }
        pinned_.clear();
        search_.meeting->lastSave = folder_.dir.string();
      }
      tellLog(LogLevel::Warning,
              "The arrangement the two ends of the search met at could not be saved in " +
                  folder_.place().string() + ": the path's halves are searched all the same" +
                  (lastSave ? ", and the search stays as it was last saved while it ran, " +
                                  pinnedDeep_ +
                                  ": a search carried on after a stop goes on from there."
                            : ", but a search carried on after a stop begins at the first move "
                              "again."));
    };
    if (!folder_.open()) {
      unsaved();
      return;
    }
    SavedSearch st;
    st.problemKey = problemKey_;
    st.searchKey = searchKey_;
    st.visited = visited_;
    st.carriedVisited = carriedVisited_;
    st.oneWayRepeats = search_.oneWayRepeats;
    st.interval = interval_;
    st.fileNumber = store_.fileNumber;
    st.nested = s_.nested;
    st.bidirectional = true;
    st.window = window_;
    st.windowEdgeRepeats = search_.windowEdgeRepeats;
    st.side[0].depth = fwd_.depth;
    st.side[1].depth = bwd_.depth;
    // (carried on as the relaxed puzzle's: the cuts stay, BTSLSV09, for the
    // halves and for what is said of the moves)
    st.side[0].carriedFrom = fwd_.carriedFrom;
    st.side[1].carriedFrom = bwd_.carriedFrom;
    // The saved search this one was made from, where it is still to delete
    // (the ends met before each had made a level and its save), stays, and
    // the meeting's state names it: the path through the meeting may yet be
    // refused (joinHalves: a path that breaks the bound of a search carried
    // on as the relaxed puzzle's), and the saved search is what is gone back
    // to then. joinHalves deletes it once the path is whole and taken.
    st.source = source_;
    st.met = true;
    st.meeting = metAt_;
    st.alike = search_.meeting->alike;
    if (!writeState(folder_.dir, st)) {
      unsaved();
      return;
    }
    // every level, and what the last save named: no set is kept
    pinned_.clear();
    fwd_ = Side{};
    bwd_ = Side{};
    folder_.keep = true;
    search_.meeting->saved = folder_.dir.string();
    tellLog(LogLevel::Debug, "Saved the search's state in " + folder_.dir.string() + ": " +
                                 savedText(st) + ". Its levels are deleted.");
  }

  // The saved search this one was made from (SavedSearch::source), still
  // to be deleted. (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b.)
  //
  // Whether this search no longer needs it: each end has made a level since
  // the search was made (deeper than the saved search was there) and holds
  // no wall. For a search carried on as the relaxed puzzle's that is each
  // end's first level, looked up in the wall and kept (the guard found
  // nothing, or the search would have ended and been deleted:
  // guardRefused); an end carried on from its first arrangement has no wall
  // and makes a level as any does. Ends that meet before that keep it
  // through the halves of their path (saveMeeting, joinHalves).
  [[nodiscard]] bool sourceDue() const {
    return source_.toFree && fwd_.depth > source_.depth[0] && bwd_.depth > source_.depth[1] &&
           fwd_.wall.empty() && bwd_.wall.empty();
  }

  // Deletes that saved search, the state that says this search no longer
  // needs it (sourceDue) being whole on the disk: called right after that
  // state, `st`, is written (saveState) or read (takeUpSource), and nowhere
  // else. True when nothing is left to delete, `st` then naming none, for
  // the state to be written again saying so: the saved search is deleted,
  // or was not there any more, or what is there is not it (kept, and told
  // why). False when it is left for another time: a stop was asked for (an
  // abort then finds the saved search as it was, and a search carried on
  // after a pause deletes it as it is taken up), its state could not be
  // read just now, or some of its files could not be deleted (tried again
  // at the next save).
  //
  // Only freeSavedSource deletes (freeSourceTold tells what it did), and
  // only the folder of the name the state records in this search's own work
  // folder, after it has read that folder's state.bin and found it the
  // saved search recorded. The stop is looked at again right before the
  // deletion begins, and the bytes it frees are in this search's state by
  // then (SavedSource::bytes).
  bool freeSource(SavedSearch& st) {
    const SourceEnd end =
        freeSourceTold(search_, problemKey_, folder_.place(), source_, SourceDone::Levels,
                       sourceTries_, search_.stop, [&](const SavedSource& counted) {
                         source_ = counted;
                         st.source = counted;
                         if (!writeState(folder_.place(), st)) {
                           tellLog(LogLevel::Debug,
                                   "The search's state could not be written again in " +
                                       folder_.place().string() +
                                       " with what the deletion of the saved search it was made "
                                       "from frees.");
                         }
                       });
    if (end != SourceEnd::Deleted && end != SourceEnd::Gone && end != SourceEnd::Kept) {
      return false;
    }
    source_ = SavedSource{};
    st.source = SavedSource{};
    // the disk it took is the search's to use now: the budget chosen again
    if (end == SourceEnd::Deleted && diskChosen_) {
      diskChosen_ = false;
      setDiskBudget();
    }
    return true;
  }

  // The state just written or read, written again with no saved search to
  // delete (freeSource said so). Where that cannot be written the state on
  // the disk still names it: the next save says it, and a search taken up
  // before that finds nothing there to delete.
  void doneWith(const SavedSearch& st) {
    if (!writeState(folder_.place(), st)) {
      tellLog(LogLevel::Debug,
              "The search's state could not be written again in " + folder_.place().string() +
                  " without the saved search it was made from: the next save says so.");
    }
  }

  // A saved search taken up (`met`: its two ends had met) whose state names
  // the saved search it was made from as still to delete. Asked to keep it
  // (SlideSettings::keepSaved), the search forgets it and its state says so
  // from now on, unless it is cut for the switch (sourceCut: there is
  // nothing in it to go back to, and the guard must know where it came
  // from). Else, where the state says the search no longer needs it (the
  // run that wrote it ended, or was killed, before it was deleted), it goes
  // now, before anything is searched. A meeting's state keeps it for the
  // path's end (saveMeeting).
  void takeUpSource(bool met) {
    if (!source_.toFree) {
      return;
    }
    if (search_.keepSaved && !sourceCut()) {
      tellLog(LogLevel::Info,
              "The saved search in " +
                  SearchFolder(search_.workDir, source_.searchKey).place().string() +
                  ", which this search was made from, is kept, as asked: this search will not "
                  "delete it.");
      source_ = SavedSource{};
      takenUp_.source = SavedSource{};
    } else if (met || !sourceDue() || !freeSource(takenUp_)) {
      return;
    }
    doneWith(takenUp_);
  }

  // The files state.bin names stay until the next save replaces them,
  // whatever the search does with the sets meanwhile: a search that ends
  // badly is left as that save has it (run).
  void pin() {
    pinned_.clear();
    // (not what is held of a level cut short, which no state names: its
    // runs go as the level's merges take them, as any expansion's do)
    forEachLiveSet(
        [&](SetPtr<Key>& set) {
          if (set) {
            pinned_.push_back(set);
          }
        },
        false);
    pinnedDeep_ = deepText();
  }

  // The disk the levels may take, chosen when the folder is made, from the
  // space free there (diskBudgetFor): a budget given is held to it, and
  // none given is half of it.
  void setDiskBudget() {
    if (!diskChosen_ && !folder_.dir.empty()) {
      // the files there already (a saved search carried on) are the
      // search's own: they count as free space it may take again, but for
      // those that are links to another search's files (a search with a
      // window of levels made from one that keeps every level), which free
      // nothing when they go
      const std::uint64_t used = store_.used().second;
      const std::uint64_t own = used - std::min(used, sharedFileBytes(folder_.dir));
      // a share of the disk asked for, held together with the bytes asked for
      const SearchDisk chosen = searchDiskFor(search_, folder_.dir, own);
      const std::uint64_t wanted = chosen.wanted;
      disk_ = chosen.disk;
      diskChosen_ = true;
      const std::string reason = diskBudgetReason(disk_);
      tellLog(LogLevel::Debug,
              "The disk the search may take in " + folder_.dir.string() + ": " +
                  bytesText(disk_.bytes) + (reason.empty() ? "" : " (" + reason + ")") +
                  (wanted == 0 ? ", none asked for" : ", " + bytesText(wanted) + " asked for") +
                  "; free there " + (disk_.free ? bytesText(*disk_.free) : "unknown") +
                  ", counting its own files " + bytesText(own) + ".");
    }
  }

  // The bytes of the files of what was taken up of a level a pause cut
  // short (levelKept_): its parts and runs.
  [[nodiscard]] std::uint64_t keptBytes() const {
    std::uint64_t bytes = 0;
    if (!levelKept_) {
      return bytes;
    }
    for (const SetPtr<Key>& set : levelKept_->parts) {
      bytes += set->bytes();
    }
    if (levelKept_->blocks) {
      for (const std::vector<SetPtr<Key>>* list :
           {&levelKept_->blocks->runs, &levelKept_->blocks->oneWay}) {
        for (const SetPtr<Key>& set : *list) {
          bytes += set->bytes();
        }
      }
    }
    return bytes;
  }

  // The disk the move a pause cut short still needs, reckoned again as the
  // saved search is taken up, once its disk is chosen and before the move
  // goes on from what was kept (D.6): the disk checks run between two
  // levels, and the disk may have filled, or the budget have been lowered,
  // since the pause. The move needs what the disk check before it reckoned
  // (nextLevelNeed, in the passes it was cut in), less the kept files,
  // which are on the disk already and count in what the search takes
  // (store_.adopt); the budget holds the levels without them, as it held
  // them before the move began (a move's runs are never held to it).
  // SlideSearch::halfBuiltRoom has the figures. False where the move has
  // not the room: the disk stop is told (diskStop's halfBuilt, error,
  // diskHeldToFree), and the caller leaves the folder as it was found.
  // Nothing is checked of work the loop drops (another end's level, a
  // later pass of an end's first level after a carry) or of a search at
  // its depth limit, which stops before the move.
  bool halfBuiltHasRoom() {
    if (!levelKept_ || !diskChosen_ || !fwd_.cur || (bidirectional_ && !bwd_.cur)) {
      return true;
    }
    // the end the loop expands next, as it picks it
    const Side& side = (bidirectional_ && bwd_.cur->size() < fwd_.cur->size()) ? bwd_ : fwd_;
    const std::uint64_t depth = std::uint64_t{fwd_.depth} + bwd_.depth;
    if (levelKept_->goalEnd != (&side == &bwd_) || levelKept_->depth != side.depth ||
        (atCut(side) && levelKept_->nextPass != 0) ||
        (search_.maxDepth != 0 && depth >= search_.maxDepth)) {
      return true;
    }
    SlideHalfBuiltRoom room;
    room.keptBytes = keptBytes();
    const std::pair<std::uint64_t, std::uint64_t> used = store_.used();
    room.usedBytes = used.second;
    room.ownBytes = used.second - std::min(used.second, sharedFileBytes(folder_.dir));
    room.memoryBytes = used.first;
    room.reserveBytes = reserve();
    room.passes = std::max(levelKept_->passes, 1U);
    const std::uint64_t whole = nextLevelNeed(side, *side.cur, room.passes);
    room.restBytes = whole > room.keptBytes ? whole - room.keptBytes : 0;
    room.anewPasses =
        search_.parts != 0 ? std::min(search_.parts, kSlideMaxParts) : kSlideAutoParts;
    room.anewBytes = nextLevelNeed(side, *side.cur, room.anewPasses);
    search_.halfBuiltRoom = room;
    const std::optional<std::uint64_t> free = freeDisk();
    const SlideHalfBuiltFit fit = halfBuiltFit(room, disk_.bytes, free);
    tellLog(LogLevel::Debug,
            "Move " + std::to_string(depth + 1) + ", which a pause cut short, keeps " +
                bytesText(room.keptBytes) + " on the disk and may take " +
                bytesText(room.restBytes) + " more in " + std::to_string(room.passes) +
                (room.passes == 1 ? " pass" : " passes") + " (made again, " +
                bytesText(room.anewBytes) + " in " + std::to_string(room.anewPasses) +
                "); the search takes " + bytesText(room.usedBytes) + " of the " +
                bytesText(disk_.bytes) + " it may, memory " + bytesText(room.memoryBytes) +
                ", a reserve of " + bytesText(room.reserveBytes) + ", free " +
                (free ? bytesText(*free) : std::string("unknown")) + ": " +
                (fit.fits            ? "it goes on."
                 : fit.dropMakesRoom ? "no room, but made again in more passes it has room."
                                     : "no room."));
    if (fit.fits) {
      return true;
    }
    SlideDiskStop d;
    d.byLimit = fit.byLimit;
    d.needBytes = fit.needBytes;
    d.freeBytes = fit.freeBytes;
    d.movableBytes = window_ != 0 ? windowMovableBytes() : keptMovableBytes();
    const std::uint64_t levels = room.usedBytes - std::min(room.usedBytes, room.keptBytes);
    const std::uint64_t lack =
        fit.byLimit ? levels - std::min(levels, disk_.bytes)
                    : fit.needBytes - std::min(fit.needBytes, fit.freeBytes);
    d.offloadHelps = !offloadOn_ && search_.offloadStoppedWhy.empty() && d.movableBytes > 0 &&
                     d.movableBytes >= lack;
    d.halfBuilt = SlideHalfBuiltStop{folder_.dir.string(), depth + 1, room, fit};
    search_.diskStop = std::move(d);
    const std::string parent = folder_.dir.parent_path().string();
    if (fit.byLimit) {
      char gb[32];
      std::snprintf(gb, sizeof(gb), "%.1f GB", static_cast<double>(disk_.bytes) / 1e9);
      const std::string reason = diskBudgetReason(disk_);
      search_.diskHeldToFree = disk_.heldToFree;
      search_.error = "The search takes more than the disk space it may use (" + std::string(gb) +
                      " in " + parent + (reason.empty() ? "" : ", " + reason) +
                      "), without the " + bytesText(room.keptBytes) + " of move " +
                      std::to_string(depth + 1) + "'s work so far: it cannot go on with that move.";
    } else {
      search_.diskHeldToFree = true;
      search_.error = "The disk is nearly full: move " + std::to_string(depth + 1) +
                      ", whose work so far takes " + bytesText(room.keptBytes) +
                      ", needs about " + bytesText(fit.needBytes) + " more in " + parent +
                      " to go on, and the disk has " + bytesText(fit.freeBytes) + " free." +
                      (fit.dropMakesRoom ? " Made again from its start, its work so far "
                                           "dropped, the move has the room."
                                         : "");
    }
    return false;
  }

  // A save asked for the next level's end (SlideSearch::saveSoon) is taken:
  // whether one was asked for. The state saved at a level's end from here
  // on is the answer, whichever of the saves there writes it.
  bool takeSaveSoon() const {
    return search_.saveSoon != nullptr &&
           search_.saveSoon->exchange(false, std::memory_order_acq_rel);
  }

  // A level cut short is searched again when the search is carried on: its
  // arrangements are not counted, here or in the progress.
  void uncount(std::uint64_t before) {
    const std::uint64_t now = visited_.exchange(before);
    if (search_.progress != nullptr) {
      search_.progress->fetch_sub(now - before, std::memory_order_relaxed);
    }
  }

  // A line for the application's log (SlideSearch::onLog).
  void tellLog(LogLevel level, const std::string& text) const {
    if (search_.onLog) {
      search_.onLog(level, text);
    }
  }

  // How far the search is, for the log.
  [[nodiscard]] std::string deepText() const {
    return std::to_string(fwd_.depth) +
           (bidirectional_ ? " + " + std::to_string(bwd_.depth) : "") + " moves deep, " +
           visitedText();
  }

  // The outcome when a set could not be made.
  SlideOutcome failed() {
    search_.error = store_.error;
    const SlideOutcome why = store_.failure.load();
    return why == SlideOutcome::NoPath ? SlideOutcome::Memory : why;
  }

  // The outcome when the search could not save itself as it ran: a failed
  // write, whatever kept the state from being written.
  SlideOutcome saveFailed() {
    if (store_.failure == SlideOutcome::NoPath) {
      store_.ioFailed();
    }
    return failed();
  }

  // SlideSearch::stopAtGrab, where it names the move from `depth` moves
  // deep, of `side`: the pass it stops and the block no grab of that pass
  // may start at (armedPass_, armedBlocks_); kNoGrabLimit for none.
  void armGrabStop(const Side& side, std::uint64_t depth) {
    armedBlocks_ = kNoGrabLimit;
    const SlideGrabStop& at = search_.stopAtGrab;
    if (!at.on || at.move != depth || (at.end >= 0 && at.end != (&side == &bwd_ ? 1 : 0))) {
      return;
    }
    armedPass_ = at.pass;
    armedBlocks_ = std::min(at.grabs, (kNoGrabLimit - 1) / kBlocksPerGrab) * kBlocksPerGrab;
  }

  // The first block of the next grab of an expansion, taken only below
  // `limit`; kNoGrabLimit when the next would start at or past it.
  static std::size_t grabBelow(std::atomic<std::size_t>& nextBlock, std::size_t limit) {
    std::size_t b0 = nextBlock.load();
    do {
      if (b0 >= limit) {
        return kNoGrabLimit;
      }
    } while (!nextBlock.compare_exchange_weak(b0, b0 + kBlocksPerGrab));
    return b0;
  }

  // An abort was asked for: what the trace and the merges, which let a
  // pause wait, end for (cleanup item 18.4).
  [[nodiscard]] bool aborted() const { return search_.stop.kind() == StopKind::Abort; }

  // The pause is told to keep nothing of the move under way
  // (SlideSearch::dropKept).
  [[nodiscard]] bool dropAsked() const { return search_.dropKept.stopRequested(); }

  // The moves the search has made, both ends together (the API's: the move
  // under way is the next).
  [[nodiscard]] std::uint64_t movesMade() const { return std::uint64_t{fwd_.depth} + bwd_.depth; }

  // How a step that could not be made ends: an abort is the stop it is
  // (the merges end for one without marking the store failed), anything
  // else a failure.
  [[nodiscard]] StepEnd stepFailed() const {
    return aborted() ? StepEnd::Stopped : StepEnd::Failed;
  }

  // Expands `cur` on every thread, with the moves made backwards when
  // `backward` (the goal end's, with nested slides); `extra` runs on one
  // thread first (the merge of the level that left memory into the visited
  // sets). A stop halts it when `mayStop`; without, an abort alone does
  // (the trace across thinned levels: a pause lets the path be given). A
  // pause heard once every block of the level's last pass is taken does
  // not halt it (see lastPass).
  //
  // With `range` (a pass of a level made in parts) only what the moves
  // reach in that range of the keys is kept. The arrangements expanded
  // count as visited when `counted` (the first pass: the later ones go
  // through the same level again); else they are told in `passTell`, when
  // set, as work of the level's merge.
  //
  // With `grabLimit` (SlideSearch::stopAtGrab) no grab starts at or past
  // that block: the threads take their grabs one at a time against it, and
  // the first refused below the level's last block asks the run's stop
  // source for a pause (grabStop_), so exactly the blocks before it are
  // expanded, whatever the thread count.
  //
  // With `keepHalt` a pause that halts it keeps the blocks done
  // (SLIDE-PAUSE-KEEP-WORK-PLAN, group D): Expanded::kept, the runs of what
  // they reached and the watermark, the block the expansion would have
  // taken next. The blocks are handed out a grab at a time by one counter,
  // so the grabs taken lie end to end from the first block to the counter's
  // last value (held to the level's blocks), and a thread leaves a grab it
  // took only through a move to the goal or a failure (it looks at the halt
  // before its next grab, never inside one): halted with neither, every
  // block below the watermark is expanded whole, once, and none from it on
  // was touched. That is not taken on trust: the blocks expanded whole are
  // counted as they are (blocksDone), and where the count is not the
  // watermark nothing is kept. An abort keeps nothing, nor does a search
  // with nowhere to save; the threads' last pieces are written as runs once
  // every thread has left the expansion (keepPieces), which an abort ends
  // and a write that fails only loses.
  //
  // With `from` the expansion takes the level up at an arrangement, those
  // before it left alone (a pause kept what they reach, and the search
  // carried on goes on with the rest: step; the tests' proof too,
  // proveKept): it begins in the block that holds that arrangement, of
  // which it expands only the arrangements from it on, so it does not
  // matter where the level's blocks are cut (BlocksKept::next); with none
  // left (ExpandFrom::none) it expands nothing, and `extra` runs all the
  // same. Its watermark and the arrangement it would have expanded next
  // (Expanded::next) are told as of any expansion, its `keys` are those it
  // expanded itself, and `grabLimit` counts the grabs it takes.
  Expanded<Key> expand(Set& cur, bool checkGoal, bool mayStop,
                       const std::function<VisitedEnd()>& extra, bool backward,
                       const KeyRange<Key>* range = nullptr, bool counted = true,
                       SlidePhaseProgress* passTell = nullptr,
                       std::size_t grabLimit = kNoGrabLimit, bool keepHalt = false,
                       const ExpandFrom* from = nullptr) {
    Expanded<Key> e;
    if (!cur.reload()) {
      store_.ioFailed();
      e.failed = true;
      return e;
    }
    const std::size_t firstBlock =
        from == nullptr ? 0 : from->none ? cur.blocks() : blockFrom(cur, from->key);
    const std::uint64_t cap =
        std::max<std::uint64_t>(kPiece * sizeof(Key), store_.budget() / 2 / (threads_ + 1));
    std::vector<std::unique_ptr<CacheLineBox<RunBuilder<Key>>>> back;
    std::vector<std::unique_ptr<CacheLineBox<RunBuilder<Key>>>> oneWay;
    for (unsigned int i = 0; i <= threads_; i++) {
      back.push_back(CacheLineBox<RunBuilder<Key>>::make(store_, cap));
      oneWay.push_back(CacheLineBox<RunBuilder<Key>>::make(store_, cap));
    }
    // (the tests' stop counts the grabs this run takes: from the block the
    // pass goes on in, where it goes on from what a pause kept)
    if (grabLimit != kNoGrabLimit) {
      grabLimit = firstBlock < kNoGrabLimit - grabLimit ? firstBlock + grabLimit : kNoGrabLimit;
    }
    std::atomic<std::size_t> nextBlock{firstBlock};
    std::atomic<bool> hit{false};
    std::atomic<bool> halt{false};
    std::atomic<bool> failed{false};
    const bool withExtra = static_cast<bool>(extra);
    // With the merge into the visited sets beside it: once the other
    // threads have expanded everything, the move waits for that merge,
    // visiting nothing, which is told (Visited). Told by the thread that
    // expands the last block, by the blocks done: the pool may lend fewer
    // threads than asked for (with as many threads as the pool has, as a
    // solve runs it, one fewer), so the threads cannot be counted down.
    // (The blocks done: those before the first, and each one a thread has
    // expanded whole, with no move to the goal and no failure seen by then.)
    std::atomic<bool> extraRunning{withExtra};
    std::atomic<std::size_t> blocksDone{firstBlock};
    // the arrangements each thread expanded (written once, as it leaves)
    std::vector<std::uint64_t> expandedBy(threads_ + 1, 0);
    // The stop is looked at before each grab of blocks: heard while a block
    // is left to take, it halts the expansion. A pause heard once none is
    // left, in the level's last pass (a level made at once, or the pass
    // whose range reaches the top of the keys), does not: the blocks taken
    // are expanded by the threads that took them, every thread flushes, and
    // the level goes on to its merges as any expanded level does (the merge
    // into the visited sets beside it, still under way, hears the pause and
    // cuts it there: the visited wait). Halting then would throw the whole
    // expansion away with nothing left of it to do. An earlier pass halts:
    // the next would hear the pause, so the level is cut either way. An
    // abort halts it wherever it is.
    const bool lastPass = range == nullptr || !range->hasHi;
    if (from != nullptr && firstBlock >= cur.blocks()) {
      // Nothing is left to expand (a pass taken up that a pause halted
      // with every block done): no thread takes a last block, so what one
      // tells as it does is told here.
      if (move_ != nullptr) {
        move_->tookLast();
        move_->expanded();
      }
      if (withExtra && search_.phase != nullptr) {
        search_.phase->begin(SlidePhase::Visited, 0);
      }
    }
    pool_->run(threads_ + (withExtra ? 1 : 0), [&](unsigned int th) {
      if (th == 0 && withExtra) {
        switch (extra()) {
          case VisitedEnd::Whole:
            if (move_ != nullptr) {
              move_->visitedMerged();
            }
            break;
          case VisitedEnd::Stopped:
            // as a stop the expanding threads hear: the level is cut short
            // and expanded again when the search is carried on
            halt.store(true);
            break;
          case VisitedEnd::Failed:
            failed.store(true);
            break;
        }
        extraRunning.store(false);
      }
      RunBuilder<Key>& b = back[th]->value;
      RunBuilder<Key>& o = oneWay[th]->value;
      SlideMover<Key>& mover = movers_[th]->value;
      // (of a move told: this thread expands from here on, and the time it
      // writes its runs in is told apart from the time it expands in)
      if (SlideMoveTell* const told = move_; told != nullptr) {
        told->joined();
        b.onWrite = [told](bool on) { told->writing(on); };
        o.onWrite = b.onWrite;
        // (and what its work takes, which a pause would keep)
        b.onRun = [told](std::uint64_t bytes) { told->ran(bytes); };
        o.onRun = b.onRun;
        b.tellHeld = told->heldCount();
        o.tellHeld = b.tellHeld;
      }
      typename Set::Reader reader(cur);
      std::vector<Key> keys;
      bool localFail = false;
      auto emit = [&](Key raw, bool oneWay) {
        const Key k = s_.canon(raw);
        if (checkGoal && s_.isGoal(k)) {
          return true;
        }
        if (range != nullptr && !range->holds(k)) {
          return false;
        }
        const bool ok = oneWay ? o.emit(k) : b.emit(k);
        if (!ok) {
          localFail = true;
        }
        return !ok;
      };
      const std::size_t blocks = cur.blocks();
      std::uint64_t mine = 0;
      while (!hit.load(std::memory_order_relaxed) && !halt.load(std::memory_order_relaxed) &&
             !failed.load(std::memory_order_relaxed)) {
        if ((mayStop ? search_.stop.stopRequested() : aborted()) &&
            (!lastPass || nextBlock.load() < blocks || aborted())) {
          halt.store(true);
          break;
        }
        // (the tests' stop inside a move: one compare a grab when it is off)
        const std::size_t b0 = grabLimit == kNoGrabLimit
                                   ? nextBlock.fetch_add(kBlocksPerGrab)
                                   : grabBelow(nextBlock, grabLimit);
        if (b0 == kNoGrabLimit && grabLimit < blocks) {
          // the grabs the tests' stop lets be taken are, and blocks are
          // left: a pause, as a user's asked here
          grabFired_.store(true);
          if (grabStop_) {
            grabStop_->request(StopKind::Pause);
          }
          halt.store(true);
          break;
        }
        if (b0 >= blocks) {
          break;
        }
        const std::size_t b1 = std::min(b0 + kBlocksPerGrab, blocks);
        if (b1 == blocks && move_ != nullptr) {
          // no block is left to take: a pause no longer halts the last pass
          move_->tookLast();
        }
        std::uint64_t n = 0;
        // (the blocks of the grab expanded whole: all of them, but for a
        // grab a move to the goal or a failure ends)
        std::size_t whole = 0;
        for (std::size_t blk = b0; blk < b1; blk++) {
          if (!reader.block(blk, keys)) {
            store_.ioFailed();
            failed.store(true);
            break;
          }
          // (the block the level is taken up in: from its arrangement on)
          if (from != nullptr && blk == firstBlock) {
            keys.erase(keys.begin(), std::lower_bound(keys.begin(), keys.end(), from->key));
          }
          if (search_.sample != nullptr && !keys.empty() && search_.sample->wanted()) {
            putSample(search_.sample, s_.decode(keys.front()));
          }
          for (const Key k : keys) {
            if (backward ? mover.movesBack(k, emit) : mover.moves(k, emit)) {
              if (localFail) {
                failed.store(true);
              } else {
                hit.store(true);
                if (move_ != nullptr) {
                  move_->hitGoal();
                }
              }
              break;
            }
          }
          n += keys.size();
          if (hit.load(std::memory_order_relaxed) || failed.load(std::memory_order_relaxed)) {
            break;
          }
          whole++;
        }
        mine += n;
        if (counted) {
          visited_.fetch_add(n);
          if (search_.progress != nullptr) {
            search_.progress->fetch_add(n, std::memory_order_relaxed);
          }
        } else if (passTell != nullptr) {
          passTell->done.fetch_add(n, std::memory_order_relaxed);
        }
        if (move_ != nullptr) {
          move_->count(n);
        }
        // the grab whole, and with it every block of the level expanded:
        // what is left of the expansion is the merge beside it, if any
        if (!hit.load(std::memory_order_relaxed) && !failed.load(std::memory_order_relaxed) &&
            blocksDone.fetch_add(whole) + whole == blocks) {
          if (move_ != nullptr) {
            move_->expanded();
          }
          if (extraRunning.load() && search_.phase != nullptr && !halt.load()) {
            search_.phase->begin(SlidePhase::Visited, 0);
          }
        }
        if (search_.onGrab) {
          search_.onGrab(b1, blocks);
        }
      }
      expandedBy[th] = mine;
      if (!hit.load() && !halt.load() && !failed.load()) {
        if (!b.finishAll() || !o.finishAll()) {
          failed.store(true);
        }
      }
    });
    e.hit = hit.load();
    e.halted = halt.load();
    e.failed = failed.load();
    if (e.hit || e.failed) {
      return e;
    }
    e.watermark = std::min(nextBlock.load(), cur.blocks());
    if (e.watermark < cur.blocks()) {
      // (taken up inside a block and halted before a grab was taken: still
      // at the arrangement it was taken up at)
      e.next = from != nullptr && e.watermark == firstBlock
                   ? std::max(from->key, cur.firstKey(e.watermark))
                   : cur.firstKey(e.watermark);
    }
    for (const std::uint64_t n : expandedBy) {
      e.keys += n;
    }
    if (e.halted) {
      // A pause's halt keeps the blocks done, where they can be saved. The
      // threads are joined: no grab is under way, and the counter stands.
      if (!keepHalt || search_.keepNothing || aborted() || !folder_.hasBase()) {
        return e;
      }
      if (blocksDone.load() != e.watermark) {
        // (never, while a thread leaves a grab it took only at the goal or
        // a failure: a block lost here would be a level with arrangements
        // missing and no error, so the move is made again instead)
        tellLog(LogLevel::Warning,
                "The pause found " + std::to_string(blocksDone.load()) + " blocks of the level "
                "expanded where " + std::to_string(e.watermark) + " were taken: nothing of the "
                "move is kept, and it is made again when the search is carried on.");
        return e;
      }
      if (!keepPieces(back, oneWay, e)) {
        return e;
      }
      e.kept = true;
    }
    for (unsigned int i = 0; i <= threads_; i++) {
      for (SetPtr<Key>& r : back[i]->value.runs) {
        e.runs.push_back(std::move(r));
      }
      for (SetPtr<Key>& r : oneWay[i]->value.runs) {
        e.oneWay.push_back(std::move(r));
      }
    }
    return e;
  }

  // The pieces the threads of an expansion still hold once a pause has
  // halted it, written as runs (RunBuilder::keep), so that the runs of
  // `back` and `oneWay` hold everything the blocks done reached: on the
  // pool's threads, a builder each at a time, files at once. Told as it
  // goes (SlideStopProgress::flushing: the bytes of keys written of those
  // held, which are known before the first is written, and beside them
  // what the save will write and the move: D.7), and timed into `e`. False
  // where an abort or a drop of the move (SlideSearch::dropKept) ended it,
  // or a run could not be written (the disk may be full): nothing is kept
  // then, and the failed write is taken back, the pause's save going on as
  // it would have without the flush (Expanded::unwritten: the stop told the
  // move's work as kept, so the caller's Warning says it is not, tellUnkept,
  // and the stop tells the move no longer).
  bool keepPieces(std::vector<std::unique_ptr<CacheLineBox<RunBuilder<Key>>>>& back,
                  std::vector<std::unique_ptr<CacheLineBox<RunBuilder<Key>>>>& oneWay,
                  Expanded<Key>& e) {
    if (dropAsked()) {
      tellDropAsked();
      return false;
    }
    std::vector<RunBuilder<Key>*> holding;
    std::uint64_t total = 0;
    for (auto* builders : {&back, &oneWay}) {
      for (auto& box : *builders) {
        if (const std::uint64_t held = box->value.held(); held != 0) {
          holding.push_back(&box->value);
          total += held;
        }
      }
    }
    if (holding.empty()) {
      return true;
    }
    // (a failed write that is not the flush's own is never taken back: none
    // is marked here, the expansion having ended whole, but the flush does
    // not rest on it)
    if (store_.failure != SlideOutcome::NoPath) {
      return false;
    }
    const auto began = std::chrono::steady_clock::now();
    SlideStopProgress* const told = search_.stopProgress;
    if (told != nullptr) {
      // What the stop's save will write once the flush is over: the sets in
      // memory, each once, those of this expansion's runs among them (they
      // go to the move's kept work, which the save writes with the rest;
      // the flush's own runs are files at once). saveState reckons the same
      // again as it begins.
      std::uint64_t saveBytes = 0;
      std::set<const Set*> seen;
      const auto add = [&](const SetPtr<Key>& set) {
        if (set && set->inMemory() && seen.insert(set.get()).second) {
          saveBytes += set->bytes();
        }
      };
      forEachLiveSet([&](SetPtr<Key>& set) { add(set); });
      for (auto* builders : {&back, &oneWay}) {
        for (auto& box : *builders) {
          for (const SetPtr<Key>& run : box->value.runs) {
            add(run);
          }
        }
      }
      told->doneBytes.store(0, std::memory_order_relaxed);
      told->totalBytes.store(saveBytes, std::memory_order_relaxed);
      told->move.store(movesMade() + 1, std::memory_order_relaxed);
      told->flushDoneBytes.store(0, std::memory_order_relaxed);
      told->flushTotalBytes.store(total, std::memory_order_relaxed);
      told->flushing.store(true, std::memory_order_release);
    }
    std::atomic<bool> cut{false};
    std::atomic<bool> unwritten{false};
    // (the tests' pace: SlideSettings::flushPaceMs)
    if (search_.flushPaceMs != 0) {
      const auto until = began + std::chrono::milliseconds(search_.flushPaceMs);
      while (std::chrono::steady_clock::now() < until) {
        if (aborted() || dropAsked()) {
          cut.store(true);
          break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
    }
    forEachIndex(*pool_, threads_, holding.size(), [&](std::size_t i) {
      // (one that cannot be kept: the rest is dropped with it)
      if (cut.load() || unwritten.load()) {
        return;
      }
      switch (holding[i]->keep(search_.stop,
                               told != nullptr ? &told->flushDoneBytes : nullptr,
                               search_.dropKept)) {
        case RunBuilder<Key>::Kept::Whole:
          break;
        case RunBuilder<Key>::Kept::Aborted:
          cut.store(true);
          break;
        case RunBuilder<Key>::Kept::Failed:
          unwritten.store(true);
          break;
      }
    });
    if (told != nullptr) {
      if (cut.load() || unwritten.load()) {
        told->move.store(0, std::memory_order_relaxed);
      }
      told->flushing.store(false, std::memory_order_release);
    }
    if (unwritten.load()) {
      // (the caller says so, once it knows what stays kept of the move: step)
      store_.forgive();
      e.unwritten = true;
    }
    if (cut.load() && dropAsked() && !aborted()) {
      tellDropAsked();
    }
    if (cut.load() || unwritten.load() || aborted()) {
      return false;
    }
    e.flushBytes = total;
    e.flushMs = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() -
                                                              began)
            .count());
    return true;
  }

  // The block of `set` (its index in memory) that holds its first
  // arrangement not below `k`: the last block that begins at or before `k`,
  // the first where `k` is below them all, and the set's blocks where no
  // arrangement is left.
  static std::size_t blockFrom(const Set& set, Key k) {
    if (set.size() == 0 || set.lastKey() < k) {
      return set.blocks();
    }
    std::size_t lo = 0;
    std::size_t hi = set.blocks();
    while (hi - lo > 1) {
      const std::size_t mid = lo + (hi - lo) / 2;
      if (k < set.firstKey(mid)) {
        hi = mid;
      } else {
        lo = mid;
      }
    }
    return lo;
  }

  // Every arrangement of `runs`, in order, each once; false when one of
  // them could not be read. For proveKept.
  static bool runKeys(const std::vector<SetPtr<Key>>& runs, std::vector<Key>& keys) {
    keys.clear();
    for (const SetPtr<Key>& run : runs) {
      if (!run->reload()) {
        return false;
      }
      typename Set::Cursor c(*run);
      Key k = 0;
      while (c.next(k)) {
        keys.push_back(k);
      }
      if (c.failed()) {
        return false;
      }
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return true;
  }

  // For the tests (SlideSearch::proveBlocksKept): the blocks a pause kept
  // of the pass it halted, `kept`, against the level expanded again as the
  // pass expanded it (`checkGoal`, `backward`, `range`).
  //
  // First the level's arrangements before the first one not expanded
  // (BlocksKept::next), one after the other on this thread, by a loop of
  // its own (not expand's, whose handing out of the blocks is what is
  // checked): the blocks before the watermark, whole, and of the
  // watermark's block those before that arrangement, which must be one of
  // that block (its first where the pass was halted between two grabs; one
  // inside it where a pass taken up inside a block, the level cut into
  // other blocks since, was halted again before it took a grab). The runs
  // kept, those taken up with those of this run, must hold exactly what
  // they reach, by each kind of move, their number must be the count kept,
  // each arrangement of a block before the watermark must lie before that
  // first one, and no move from them may reach the goal. So nothing before
  // it is lost or expanded twice into another level, and nothing from it on
  // is in the runs.
  //
  // Then the rest of the level expanded afresh by expand from that
  // arrangement on, as the search carried on expands it, and the whole
  // pass at once, as a search never stopped does: the runs kept with the
  // rest's must come to the whole pass's, kind for kind, and the
  // arrangements expanded add up to the level's. A level's merges take
  // their runs as one set of arrangements (one in several runs counts
  // once), so the level and its counts are then those of the pass never
  // stopped. And the same of a copy of the level cut into other blocks, in
  // which the arrangement lies inside a block: the stop's save cuts a
  // level it writes from memory anew, so the search carried on may meet it
  // so.
  //
  // Nothing of it is counted, told or kept. The pause that halted the pass
  // is not heard; an abort ends it, and nothing is then said to be wrong.
  SlideBlocksProof proveKept(Set& cur, const BlocksKept& kept, bool checkGoal, bool backward,
                             const KeyRange<Key>* range) {
    SlideBlocksProof proof;
    const auto wrong = [&proof](const std::string& what) {
      proof.wrong += (proof.wrong.empty() ? "" : "; ") + what;
    };
    const auto differ = [&wrong](const std::vector<Key>& have, const std::vector<Key>& want,
                                 const std::string& what) {
      if (have != want) {
        std::vector<Key> lost;
        std::vector<Key> added;
        std::ranges::set_difference(want, have, std::back_inserter(lost));
        std::ranges::set_difference(have, want, std::back_inserter(added));
        wrong(what + ": " + std::to_string(have.size()) + " arrangements where there are " +
              std::to_string(want.size()) + " (" + std::to_string(lost.size()) + " missing, " +
              std::to_string(added.size()) + " too many)");
      }
    };
    // (quiet: the expansions here are no part of the move)
    SlideMoveTell* const move = std::exchange(move_, nullptr);
    const auto onGrab = std::exchange(search_.onGrab, nullptr);
    auto* const sample = std::exchange(search_.sample, nullptr);
    const auto check = [&] {
      std::vector<Key> back;
      std::vector<Key> oneWay;
      std::vector<Key> keptBack;
      std::vector<Key> keptOne;
      std::vector<Key> all;
      std::uint64_t arrangements = 0;
      bool goal = false;
      bool past = false;
      if (!cur.reload()) {
        wrong("the level could not be read");
        return;
      }
      // (the first arrangement not expanded: in the watermark's block, and
      // none once every block is done; that it is an arrangement of that
      // block is looked at as the block is read)
      if (kept.watermark > cur.blocks() || kept.of != cur.blocks() ||
          kept.next.has_value() != (kept.watermark < cur.blocks()) ||
          (kept.next && (blockFrom(cur, *kept.next) != kept.watermark ||
                         *kept.next < cur.firstKey(kept.watermark)))) {
        wrong("the watermark " + std::to_string(kept.watermark) + " of " +
              std::to_string(kept.of) + " blocks, of a level of " +
              std::to_string(cur.blocks()) + ", or its first arrangement not expanded");
        return;
      }
      bool nextThere = !kept.next.has_value();
      {
        SlideMover<Key>& mover = movers_[0]->value;
        typename Set::Reader reader(cur);
        std::vector<Key> keys;
        const auto emit = [&](Key raw, bool one) {
          const Key k = s_.canon(raw);
          if (checkGoal && s_.isGoal(k)) {
            goal = true;
          } else if (range == nullptr || range->holds(k)) {
            (one ? oneWay : back).push_back(k);
          }
          return false;
        };
        for (std::size_t blk = 0; blk < cur.blocks(); blk++) {
          if (!reader.block(blk, keys)) {
            wrong("a block of the level could not be read");
            return;
          }
          all.insert(all.end(), keys.begin(), keys.end());
          if (blk > kept.watermark) {
            continue;
          }
          if (blk == kept.watermark && kept.next) {
            // (the block the pass goes on in: its arrangements before the
            // first one not expanded, none where that is the block's first)
            const auto at = std::lower_bound(keys.begin(), keys.end(), *kept.next);
            nextThere = at != keys.end() && *at == *kept.next;
            keys.erase(at, keys.end());
          }
          for (const Key k : keys) {
            past = past || (kept.next && !(k < *kept.next));
            (void)(backward ? mover.movesBack(k, emit) : mover.moves(k, emit));
          }
          arrangements += keys.size();
        }
      }
      if (!nextThere) {
        wrong("the first arrangement not expanded is none of the watermark's block");
        return;
      }
      for (std::vector<Key>* reached : {&back, &oneWay}) {
        std::sort(reached->begin(), reached->end());
        reached->erase(std::unique(reached->begin(), reached->end()), reached->end());
      }
      if (!runKeys(kept.runs, keptBack) || !runKeys(kept.oneWay, keptOne)) {
        wrong("a run kept could not be read");
        return;
      }
      proof.checked = true;
      if (goal) {
        wrong("an arrangement before the first one not expanded reaches the goal");
      }
      if (past) {
        wrong("a block before the watermark holds the first arrangement not expanded or one "
              "after it");
      }
      differ(keptBack, back, "the runs kept against the arrangements before the first one "
                             "not expanded");
      differ(keptOne, oneWay, "the one-way runs kept against the arrangements before the first "
                              "one not expanded");
      if (kept.keys != arrangements) {
        wrong("what is kept is counted as " + std::to_string(kept.keys) +
              " arrangements expanded, and " + std::to_string(arrangements) +
              " lie before the first one not expanded");
      }

      // the level cut into other blocks: a short first block, then the rest
      // (joined as the parts of a merge are, their blocks as they are)
      std::vector<SetPtr<Key>> pieces;
      const std::size_t head = std::min<std::size_t>(all.size(), levels::kBlockKeys / 3 + 1);
      for (const auto& [from, to] : {std::pair<std::size_t, std::size_t>{0, head},
                                     std::pair<std::size_t, std::size_t>{head, all.size()}}) {
        SetPtr<Key> piece = store_.make((to - from) * sizeof(Key), false, false);
        if (!piece || !piece->addAll(all.begin() + static_cast<std::ptrdiff_t>(from),
                                     all.begin() + static_cast<std::ptrdiff_t>(to)) ||
            !store_.finish(piece)) {
          wrong("the level could not be copied");
          return;
        }
        if (piece->size() != 0) {
          pieces.push_back(std::move(piece));
        }
      }
      const SetPtr<Key> recut = pieces.empty() ? nullptr : joinParts(pieces, store_);
      if (!recut || recut->size() != cur.size()) {
        wrong("the level could not be copied");
        return;
      }

      const std::function<VisitedEnd()> none;
      ExpandFrom from;
      from.none = !kept.next.has_value();
      if (kept.next) {
        from.key = *kept.next;
      }
      Expanded<Key> whole = expand(cur, checkGoal, false, none, backward, range, false, nullptr);
      std::vector<Key> wholeBack;
      std::vector<Key> wholeOne;
      if (!whole.failed && !whole.halted && !whole.hit &&
          (!runKeys(whole.runs, wholeBack) || !runKeys(whole.oneWay, wholeOne))) {
        wrong("a run of the whole pass could not be read");
        return;
      }
      for (Set* level : {&cur, recut.get()}) {
        const std::string which = level == &cur ? "" : ", the level cut into other blocks";
        Expanded<Key> rest = expand(*level, checkGoal, false, none, backward, range, false,
                                    nullptr, kNoGrabLimit, false, &from);
        if (aborted()) {
          return;
        }
        if (rest.failed || whole.failed || rest.halted || whole.halted) {
          wrong("the level could not be expanded again" + which);
          return;
        }
        if (rest.hit != whole.hit) {
          wrong("the goal is reached by what is left of the level or by the whole pass, not by "
                "both" + which);
          return;
        }
        if (whole.hit) {
          // (what is left reaches the goal: the pass ends there, in a
          // search carried on as in one never stopped)
          return;
        }
        std::vector<Key> restKeys;
        for (const bool one : {false, true}) {
          if (!runKeys(one ? rest.oneWay : rest.runs, restKeys)) {
            wrong("a run of the level expanded again could not be read" + which);
            return;
          }
          std::vector<Key> both;
          std::ranges::set_union(one ? keptOne : keptBack, restKeys, std::back_inserter(both));
          differ(both, one ? wholeOne : wholeBack,
                 std::string(one ? "the one-way runs" : "the runs") +
                     " kept with those of the rest of the level, against the whole pass" + which);
        }
        if (kept.keys + rest.keys != whole.keys || whole.keys != cur.size()) {
          wrong("the blocks kept (" + std::to_string(kept.keys) + " arrangements) and the rest "
                "of the level (" + std::to_string(rest.keys) + ") against the whole pass (" +
                std::to_string(whole.keys) + ") and the level (" + std::to_string(cur.size()) +
                ")" + which);
        }
      }
      proof.wholeChecked = true;
    };
    check();
    move_ = move;
    search_.onGrab = onGrab;
    search_.sample = sample;
    return proof;
  }

  // The keys that cut a level made in `parts` passes into ranges of about
  // as many arrangements each, in rising order: quantiles of the level being
  // expanded, among whose keys the next level's lie much as its own do (a
  // sample of its blocks' first keys; of a small level, of every key). Fewer
  // than parts - 1 where the level is too small to tell them apart. False
  // when the level could not be read.
  bool partCuts(Set& cur, unsigned int parts, std::vector<Key>& cuts) {
    cuts.clear();
    if (parts <= 1 || cur.size() == 0) {
      return true;
    }
    if (!cur.reload()) {
      store_.ioFailed();
      return false;
    }
    std::vector<Key> sample;
    if (cur.blocks() < kPartSampleBlocks) {
      typename Set::Cursor c(cur);
      Key k = 0;
      while (c.next(k)) {
        sample.push_back(k);
      }
      if (c.failed()) {
        store_.ioFailed();
        return false;
      }
    } else {
      const std::size_t stride = std::max<std::size_t>(1, cur.blocks() / 4096);
      for (std::size_t b = 0; b < cur.blocks(); b += stride) {
        sample.push_back(cur.firstKey(b));
      }
    }
    for (unsigned int p = 1; p < parts && !sample.empty(); p++) {
      const Key cut = sample[sample.size() * p / parts];
      if (cuts.empty() || cuts.back() < cut) {
        cuts.push_back(cut);
      }
    }
    return true;
  }

  // The level after side.cur into next: everything one move from it that is
  // in neither it nor side.prev (nor, by a one-way move, in any older
  // level of the side; with a window of levels, in any level of the
  // window). With `intersect`, the first arrangement of next also in it
  // (met). oneWayReached and oneWayNew count the level's one-way moves, and
  // edgeRepeats those of them found in the oldest level of a whole window.
  // The goal end of a search with nested slides takes the moves backwards:
  // its levels are the arrangements so many moves before the goal. The
  // merges end for an abort (Stopped), not for a pause: a level expanded is
  // merged, so that a pause does not throw its expansion away.
  //
  // With `parts` above 1 the level is made in that many passes
  // (SlideSettings::parts; fewer where partCuts finds fewer ranges, which
  // `madeIn` tells): each expands side.cur whole, keeps what the moves
  // reach in its range of the keys and merges that as a level made at once
  // merges everything, so the runs and the stages of a merge are one
  // range's. The ranges go in rising order: the parts their merges write
  // are the level's, in order, joined at the end as the parts of one merge
  // are. A stop heard while a pass expands cuts the whole level short, but
  // for a pause heard once every block of the last pass is taken (expand).
  // A pause heard in a later pass, of a level that is no end's first after
  // a carry (`wall`), keeps the passes done (levelKept_): the stop's save
  // names their parts in the sidecar beside the state (kPartsFile), and the
  // search carried on takes them up (resume) and goes on from the next pass with
  // the same cuts, levelKept_ then this step's start, `parts` ignored; any
  // other stop throws them away, and the level is made again from its first
  // pass. The arrangements expanded are counted once, in the first pass,
  // which also checks every move for the goal; `extra` runs beside the
  // first pass the step expands (of a level taken up so, its next).
  //
  // A pause that halts a pass's expansion also hands the stop's save the
  // blocks that pass had expanded (LevelKept::blocks, from expand: their
  // runs and the watermark; SLIDE-PAUSE-KEEP-WORK-PLAN, group D), in the
  // first pass of any level, an end's first after a carry too (nothing of
  // the wall is looked up before a pass's merges), and in a later pass
  // where the passes done are kept; the stop's save names their runs in
  // the sidecar too. The merge into the visited sets beside
  // the pass is no part of what is kept: stopped, it leaves the level that
  // waited whole in the sets or still out of them, which the search carried
  // on finds by itself (restoreVisited), so a pause that comes once every
  // block is expanded, in that merge, keeps the whole expansion.
  //
  // A level taken up with such blocks (levelKept_'s, from the sidecar)
  // goes on in the pass they are of: it is expanded from the first
  // arrangement not expanded (expand's `from`), the runs kept go to the
  // pass's merges before its own, and the goal is looked for in the rest
  // alone (no block a pause kept reached it: that ends a step). The
  // sidecar that names those runs stays on the disk until that expansion
  // has ended, and is taken away before a merge takes a run
  // (forgetSidecar): a run killed before then finds the folder as the pause
  // left it. Halted again by a pause, the pass keeps what was taken up
  // with what it expanded since, the stop's save replacing the sidecar.
  //
  // With `wall` (the first level of an end carried on as the relaxed
  // puzzle's: wallLook) every arrangement of the level is looked up in
  // wall->every besides the newest two levels, in each pass, and the
  // one-way moves' in wall->oneWay; `found` (its levels wall->levels) gets
  // what was found in each, and where the guard's level held an arrangement
  // no newer level holds the level ends there, not kept (Guard). The
  // arrangement met is one of the level as it is kept.
  StepEnd step(Side& side, const SetPtr<Key>& intersect, bool checkGoal, bool mayStop,
               const std::function<VisitedEnd()>& extra, unsigned int parts, SetPtr<Key>& next,
               std::optional<Key>& met, std::uint64_t& oneWayReached, std::uint64_t& oneWayNew,
               std::uint64_t& edgeRepeats, unsigned int* madeIn = nullptr,
               const WallLook* wall = nullptr, SlideWallRepeats* found = nullptr) {
    SL_ASSERT(wall == nullptr || (found != nullptr && found->levels.size() == wall->every.size()));
    std::vector<Key> cuts;
    // the level's parts, in key order, the first arrangement met, and what
    // each pass came to
    std::vector<SetPtr<Key>> level;
    std::optional<Key> first;
    std::vector<std::uint64_t> passSizes;
    oneWayReached = 0;
    oneWayNew = 0;
    edgeRepeats = 0;
    unsigned int firstPass = 0;
    // of the pass a pause halted, taken up: the blocks it had expanded
    std::optional<BlocksKept> taken;
    if (levelKept_) {
      // a level a pause cut short, taken up (resume): what its passes done
      // came to, the pass to go on with, and what that pass had expanded.
      // (Of an end's first level after a carry only the first pass is ever
      // taken up: the wall is looked in by the merges alone, which are all
      // still to come, so `found` counts as in a level never stopped.)
      LevelKept kept = std::move(*levelKept_);
      levelKept_.reset();
      SL_ASSERT((wall == nullptr || kept.nextPass == 0) && kept.depth == side.depth);
      cuts = std::move(kept.cuts);
      level = std::move(kept.parts);
      first = kept.first;
      passSizes = std::move(kept.passSizes);
      oneWayReached = kept.oneWayReached;
      oneWayNew = kept.oneWayNew;
      edgeRepeats = kept.edgeRepeats;
      firstPass = kept.nextPass;
      taken = std::move(kept.blocks);
    } else if (!partCuts(*side.cur, parts, cuts)) {
      return StepEnd::Failed;
    }
    if (move_ != nullptr) {
      // what a pause keeps of this move: the halt's blocks where it can save
      // them, the passes done (of an end's first level after a carry, only
      // its first pass's blocks: below); and whether it goes on from what
      // a pause kept
      move_->keeping(mayStop && folder_.hasBase() && !search_.keepNothing, wall == nullptr);
      if (firstPass > 0 || taken.has_value()) {
        move_->carriedOn();
      }
    }
    const auto passes = static_cast<unsigned int>(cuts.size()) + 1;
    if (madeIn != nullptr) {
      *madeIn = passes;
    }
    // With a window of levels: its levels before the newest two, the oldest
    // first, each looked in as it is.
    std::vector<SetPtr<Key>> older;
    if (window_ != 0) {
      for (const auto& stored : side.stored) {
        older.push_back(stored.second);
      }
    }
    SlidePhaseProgress* tell = search_.phase;
    for (unsigned int pass = firstPass; pass < passes; pass++) {
      KeyRange<Key> range;
      if (pass > 0) {
        range.hasLo = true;
        range.lo = cuts[pass - 1];
      }
      if (pass + 1 < passes) {
        range.hasHi = true;
        range.hi = cuts[pass];
      }
      if (move_ != nullptr) {
        move_->pass(pass + 1, passes, setBytes(level));
      }
      if (passes > 1 && search_.onPart) {
        search_.onPart(pass, passes);
      }
      // A later pass visits nothing new: the level it goes through again is
      // told as work of the merge it ends in.
      if (pass > 0 && tell != nullptr) {
        tell->begin(SlidePhase::Merging, side.cur->size());
      }
      const bool backward = &side == &bwd_ && s_.nested;
      const KeyRange<Key>* const inRange = passes > 1 ? &range : nullptr;
      // The pass a pause halted goes on at the first arrangement it had not
      // expanded (BlocksKept::next; nothing is left where it had expanded
      // them all): the arrangements before it are told as done already
      // (loop has counted the first pass's in again: LevelKept::counted),
      // their runs go into the pass's own below, and no move from them
      // reached the goal (that ends a step, no pause), so the goal is
      // looked for in the rest alone.
      const bool goesOn = taken.has_value() && pass == firstPass;
      ExpandFrom from;
      if (goesOn) {
        from.none = !taken->next.has_value();
        from.key = taken->next.value_or(Key{0});
        search_.blocksTakenUp = taken->watermark;
        search_.keysTakenUp = taken->keys;
        if (move_ != nullptr) {
          move_->tookUp(taken->keys, setBytes(taken->runs) + setBytes(taken->oneWay));
        }
        if (pass > 0 && tell != nullptr) {
          tell->done.fetch_add(taken->keys, std::memory_order_relaxed);
        }
      }
      // (a later pass of an end's first level after a carry keeps nothing:
      // its passes done are not kept, and their blocks alone are no use)
      Expanded<Key> e = expand(*side.cur, checkGoal, mayStop,
                               pass == firstPass ? extra : std::function<VisitedEnd()>(),
                               backward, inRange, pass == 0, tell,
                               pass == armedPass_ ? armedBlocks_ : kNoGrabLimit,
                               mayStop && (pass == 0 || wall == nullptr),
                               goesOn ? &from : nullptr);
      if (goesOn) {
        search_.takenUpRest = e.keys;
        if (e.halted && !e.kept && !aborted()) {
          // Paused again, and what this run expanded could not be kept (its
          // last runs not written: keepPieces): what was taken up is still
          // everything before the arrangement it was taken up at, its runs
          // as they were, and is kept as it was.
          e.kept = true;
          e.keys = 0;
          e.flushBytes = 0;
          e.flushMs = 0;
          e.next = taken->next;
          e.watermark = taken->next ? blockFrom(*side.cur, *taken->next) : side.cur->blocks();
        }
        if (e.halted && e.kept) {
          // Paused again in the same pass: what is kept is what was taken
          // up and what this run expanded after it, together everything
          // before the arrangement it would go on from now. The sidecar
          // that is on the disk still names files that are as they were
          // (the stop's save replaces it at one stroke).
          e.keys += taken->keys;
          e.runs.insert(e.runs.begin(), std::make_move_iterator(taken->runs.begin()),
                        std::make_move_iterator(taken->runs.end()));
          e.oneWay.insert(e.oneWay.begin(), std::make_move_iterator(taken->oneWay.begin()),
                          std::make_move_iterator(taken->oneWay.end()));
          e.flushBytes += taken->flushBytes;
        } else {
          // The pass is expanded (or the step ends here, with nothing kept
          // of what it expanded): the runs taken up are the merges' from
          // here on, or go. The sidecar that names them goes first.
          const bool named = sidecarThere_;
          tellKeptTakeUp(SlideTakeUpStep::Expanded);
          forgetSidecar();
          if (named && search_.onKeptTakeUp) {
            search_.onKeptTakeUp(SlideTakeUpStep::Forgotten);
          }
          if (!e.failed && !e.hit && !e.halted) {
            e.runs.insert(e.runs.begin(), std::make_move_iterator(taken->runs.begin()),
                          std::make_move_iterator(taken->runs.end()));
            e.oneWay.insert(e.oneWay.begin(), std::make_move_iterator(taken->oneWay.begin()),
                            std::make_move_iterator(taken->oneWay.end()));
          }
        }
        taken.reset();
      }
      // (a pause's halt keeps the passes done, and what this one expanded)
      const bool keeps = e.halted && !search_.keepNothing &&
                         (e.kept || (pass > 0 && wall == nullptr && !aborted()));
      if (e.unwritten && !aborted()) {
        // The pause's flush could not write what this run expanded of the
        // pass, which the stop had told as kept: said, with what stays kept
        // of the move (the passes done, what was taken up) or that nothing
        // does. (An abort throws the search away: its own line says so.)
        tellUnkept("its files could not be written in " + folder_.dir.string() +
                       "; the disk may be full",
                   keeps);
      }
      if (!goesOn && pass == firstPass && !keeps) {
        // (passes taken up with no blocks of the next: their sidecar goes
        // as that pass's expansion ends, as one with blocks does; a pause
        // that keeps them again leaves it for its save to replace)
        forgetSidecar();
      }
      if (e.failed) {
        return StepEnd::Failed;
      }
      if (e.hit) {
        return StepEnd::Hit;
      }
      if (e.halted) {
        // A pause: kept for the stop's save (run), which writes them
        // beside the state or drops them, are the passes done (a pause in
        // a later pass) and the blocks done of this one (e.kept).
        // (loop counts the first pass's arrangements in: `counted`.)
        if (keeps) {
          levelKept_ = LevelKept{.goalEnd = &side == &bwd_,
                                 .depth = side.depth,
                                 .passes = passes,
                                 .nextPass = pass,
                                 .cuts = std::move(cuts),
                                 .parts = std::move(level),
                                 .passSizes = std::move(passSizes),
                                 .oneWayReached = oneWayReached,
                                 .oneWayNew = oneWayNew,
                                 .edgeRepeats = edgeRepeats,
                                 .first = first};
          if (e.kept) {
            levelKept_->blocks = BlocksKept{.watermark = e.watermark,
                                            .of = side.cur->blocks(),
                                            .next = e.next,
                                            .keys = e.keys,
                                            .runs = std::move(e.runs),
                                            .oneWay = std::move(e.oneWay),
                                            .flushBytes = e.flushBytes,
                                            .flushMs = e.flushMs};
            if (search_.proveBlocksKept) {
              search_.blocksProof =
                  proveKept(*side.cur, *levelKept_->blocks, checkGoal, backward, inRange);
            }
          }
        }
        return StepEnd::Stopped;
      }
      std::vector<SetPtr<Key>> runs = std::move(e.runs);
      // Told from here to the pass's end: the merges, which visit nothing.
      // The last merge takes the runs and what the one-way merge leaves of
      // its own, at most all of them.
      const std::uint64_t oneWayKeys = keysOf(e.oneWay);
      if (tell != nullptr) {
        if (pass == 0) {
          tell->begin(SlidePhase::Merging, keysOf(runs) + oneWayKeys);
        } else {
          tell->total.fetch_add(keysOf(runs) + oneWayKeys, std::memory_order_relaxed);
        }
      }
      if (move_ != nullptr) {
        move_->merging();
      }
      if (!e.oneWay.empty()) {
        // The arrangements reached only by moves that cannot be made
        // backwards may be anywhere in the older levels.
        Merge<Key> one;
        one.inputs = std::move(e.oneWay);
        one.subtract = {side.cur, side.prev};
        one.filter = &side.visited;
        if (wall != nullptr) {
          // (the window's levels and the wall's, the newest first)
          one.filter = wall->oneWay.empty() ? nullptr : &wall->oneWay;
          one.perFilter = true;
        } else if (window_ != 0) {
          // (none yet, or a window of two: nothing to look in)
          one.filter = older.empty() ? nullptr : &older;
          one.perFilter = true;
        }
        one.tell = tell;
        one.abort = &search_.stop;
        if (!runMerge(one, store_, *pool_, threads_)) {
          return stepFailed();
        }
        oneWayReached += one.produced + one.dropped;
        oneWayNew += one.produced;
        // the repeats found in the window's oldest level, once the window is
        // whole (before that its oldest level is the end's first: nothing is
        // older). The level is the window's edge only when others are looked
        // in too (a window of 4 or more: SlideSearch::windowEdgeRepeats).
        // Never counted from a wall's level: with a wall the window's oldest
        // is the last of its own levels in the list, which has the newest
        // first.
        if (wall != nullptr) {
          if (window_ > 2 && older.size() == window_ - 2 && one.droppedIn.size() >= older.size()) {
            edgeRepeats += one.droppedIn[older.size() - 1];
          }
          for (std::size_t k = 0; k < found->levels.size() && k < one.droppedIn.size(); k++) {
            found->levels[k].oneWay += one.droppedFirst[k];
            found->levels[k].inLevel += one.droppedIn[k];
          }
        } else if (window_ > 2 && older.size() == window_ - 2 && !one.droppedIn.empty()) {
          edgeRepeats += one.droppedIn.front();
        }
        if (tell != nullptr) {
          tell->total.fetch_sub(oneWayKeys - std::min(oneWayKeys, one.produced),
                                std::memory_order_relaxed);
        }
        for (SetPtr<Key>& p : one.parts) {
          runs.push_back(std::move(p));
        }
      }
      Merge<Key> m;
      m.inputs = std::move(runs);
      m.subtract = {side.cur, side.prev};
      m.intersect = intersect;
      m.tell = tell;
      m.counted = true;
      m.abort = &search_.stop;
      // with loose stops the level is what dropCovered leaves of the parts
      m.kept = !s_.loose;
      // The first level of an end carried on: every arrangement of it may
      // be one of the end's older levels (wallLook).
      if (wall != nullptr && !wall->every.empty()) {
        m.filter = &wall->every;
        m.perFilter = true;
      }
      if (!runMerge(m, store_, *pool_, threads_)) {
        return stepFailed();
      }
      if (wall != nullptr && !wall->every.empty()) {
        for (std::size_t k = 0; k < found->levels.size(); k++) {
          found->levels[k].twoWay += m.droppedFirst[k];
          found->levels[k].inLevel += m.droppedIn[k];
        }
        // the guard's level holds an arrangement that no newer level does:
        // older levels, not looked in, may hold more (a level made in parts
        // ends at the first part that finds one: the count is so far)
        if (wall->guard && found->levels.back().twoWay + found->levels.back().oneWay != 0) {
          guardPartial_ = pass + 1 < passes;
          return StepEnd::Guard;
        }
      }
      // (the ranges rise: the first pass that meets has the lowest)
      if (!first) {
        first = m.met;
      }
      for (SetPtr<Key>& p : m.parts) {
        level.push_back(std::move(p));
      }
      passSizes.push_back(m.produced);
      if (move_ != nullptr) {
        move_->passDone();
      }
    }
    met = first;
    // how evenly the cuts fell: a pass's share of the level is its share of
    // the runs, which is what the passes are for
    if (passes > 1) {
      std::string sizes;
      for (const std::uint64_t size : passSizes) {
        sizes += (sizes.empty() ? "" : ", ") + std::to_string(size);
      }
      tellLog(LogLevel::Debug, "The level was made in " + std::to_string(passes) +
                                   " parts, its keys cut where a sample of the level before "
                                   "says: " + sizes + " arrangements" +
                                   (firstPass > 0 ? " (the first " + std::to_string(firstPass) +
                                                        " before a pause)."
                                                  : "."));
    }
    if (level.empty()) {
      next = store_.make(0);
      if (!next || !store_.finish(next)) {
        return stepFailed();
      }
      return StepEnd::Next;
    }
    if (s_.loose && !dropCovered(side, level)) {
      return stepFailed();
    }
    next = joinParts(level, store_);
    return next ? StepEnd::Next : stepFailed();
  }

  // Loose stops: the parts of a new level without the arrangements that an
  // arrangement searched before, or another of the level, stands for
  // (SlideSpace::covers): every move from them is a move from that one.
  // Without this a piece left in place by a move that depended on it would
  // be searched in place all over again, beside the arrangements that have
  // it loose.
  bool dropCovered(Side& side, std::vector<SetPtr<Key>>& parts) {
    std::vector<SetPtr<Key>> in = side.visited;
    for (const SetPtr<Key>& set : {side.prev, side.cur}) {
      if (set && set->size() != 0) {
        in.push_back(set);
      }
    }
    in.insert(in.end(), parts.begin(), parts.end());
    for (const SetPtr<Key>& set : in) {
      if (!set->reload()) {
        store_.ioFailed();
        return false;
      }
    }
    std::vector<std::pair<std::size_t, std::size_t>> blocks;
    for (std::size_t p = 0; p < parts.size(); p++) {
      for (std::size_t b = 0; b < parts[p]->blocks(); b++) {
        blocks.emplace_back(p, b);
      }
    }
    const std::uint64_t cap =
        std::max<std::uint64_t>(kPiece * sizeof(Key), store_.budget() / 2 / (threads_ + 1));
    std::vector<std::unique_ptr<CacheLineBox<RunBuilder<Key>>>> drop;
    for (unsigned int i = 0; i <= threads_; i++) {
      drop.push_back(CacheLineBox<RunBuilder<Key>>::make(store_, cap));
    }
    std::atomic<std::size_t> nextBlock{0};
    std::atomic<bool> failed{false};
    pool_->run(threads_, [&](unsigned int th) {
      RunBuilder<Key>& out = drop[th]->value;
      std::vector<std::unique_ptr<typename Set::Reader>> readers;
      readers.reserve(in.size());
      for (const SetPtr<Key>& set : in) {
        readers.push_back(std::make_unique<typename Set::Reader>(*set, std::size_t{1} << 12));
      }
      std::vector<std::unique_ptr<typename Set::Reader>> own;
      own.reserve(parts.size());
      for (const SetPtr<Key>& part : parts) {
        own.push_back(std::make_unique<typename Set::Reader>(*part));
      }
      std::vector<Key> keys;
      std::vector<Key> over;
      std::vector<std::uint64_t> occ;
      // each arrangement that stands for one of keys, and which
      std::vector<std::pair<Key, std::size_t>> cand;
      std::vector<Key> look;
      std::vector<char> found;
      while (!failed.load(std::memory_order_relaxed)) {
        const std::size_t at = nextBlock.fetch_add(1);
        if (at >= blocks.size()) {
          break;
        }
        // an abort ends it as a failure does; step tells the two apart
        if (aborted()) {
          failed.store(true);
          break;
        }
        if (!own[blocks[at].first]->block(blocks[at].second, keys)) {
          store_.ioFailed();
          failed.store(true);
          break;
        }
        cand.clear();
        for (std::size_t k = 0; k < keys.size(); k++) {
          over.clear();
          s_.covers(keys[k], occ, over);
          for (const Key c : over) {
            cand.emplace_back(c, k);
          }
        }
        if (cand.empty()) {
          continue;
        }
        std::sort(cand.begin(), cand.end());
        look.clear();
        for (const std::pair<Key, std::size_t>& c : cand) {
          if (look.empty() || look.back() != c.first) {
            look.push_back(c.first);
          }
        }
        found.assign(look.size(), 0);
        for (std::size_t f = 0; f < in.size(); f++) {
          if (!readers[f]->ok() ||
              !in[f]->find(look.data(), look.size(), found.data(), *readers[f])) {
            store_.ioFailed();
            failed.store(true);
            break;
          }
        }
        std::size_t l = 0;
        for (const std::pair<Key, std::size_t>& c : cand) {
          if (look[l] != c.first) {
            l++;
          }
          if (found[l] != 0 && !out.emit(keys[c.second])) {
            failed.store(true);
            break;
          }
        }
      }
      if (!failed.load() && !out.finishAll()) {
        failed.store(true);
      }
    });
    if (failed.load()) {
      return false;
    }
    Merge<Key> covered;
    for (unsigned int i = 0; i <= threads_; i++) {
      for (SetPtr<Key>& r : drop[i]->value.runs) {
        covered.inputs.push_back(std::move(r));
      }
    }
    if (covered.inputs.empty()) {
      return true;
    }
    covered.tell = search_.phase;
    covered.abort = &search_.stop;
    if (!runMerge(covered, store_, *pool_, threads_)) {
      return false;
    }
    const SetPtr<Key> gone = joinParts(covered.parts, store_);
    if (!gone) {
      return false;
    }
    Merge<Key> rest;
    rest.inputs = std::move(parts);
    rest.subtract = {gone};
    rest.kept = true;
    rest.tell = search_.phase;
    rest.abort = &search_.stop;
    if (!runMerge(rest, store_, *pool_, threads_)) {
      return false;
    }
    parts = std::move(rest.parts);
    return true;
  }

  // The level that left the two newest: kept for tracing the path back
  // when it is one the interval keeps (every level with nested slides,
  // which also go into the visited sets), else freed. The start is kept
  // from the beginning (start).
  //
  // With a window of levels it joins the window's older levels, and every
  // level that has left the window goes: its file with it, unless the last
  // save names it (pin), which the return then says, so that the caller
  // saves again and the file goes too.
  bool ageOut(Side& side, const SetPtr<Key>& old, unsigned int level) {
    if (!old) {
      return false;
    }
    if (window_ != 0) {
      side.stored.emplace_back(level, old);
      const auto left = [&](const std::pair<unsigned int, SetPtr<Key>>& e) {
        return e.first + window_ <= side.depth;
      };
      bool named = false;
      for (const std::pair<unsigned int, SetPtr<Key>>& e : side.stored) {
        named = named || (left(e) && std::ranges::find(pinned_, e.second) != pinned_.end());
      }
      std::erase_if(side.stored, left);
      return named;
    }
    if (s_.nested) {
      if (level != 0) {
        side.stored.emplace_back(level, old);
      }
      // the start too: a one-way move may lead back to it
      side.pending = old;
    } else if (level != 0 && level % interval_ == 0) {
      // only kept for tracing the path back: no index till then
      old->release();
      store_.refresh(old);
      side.stored.emplace_back(level, old);
    }
    return false;
  }

  // The keys insertVisited goes through to put `newest` into `sets`: the
  // merges it makes, each of two sets whose levels are disjoint.
  static std::uint64_t visitedWork(const Set& newest, const std::vector<SetPtr<Key>>& sets) {
    std::vector<std::uint64_t> sizes;
    sizes.reserve(sets.size() + 1);
    for (const SetPtr<Key>& set : sets) {
      sizes.push_back(set->size());
    }
    sizes.push_back(newest.size());
    std::uint64_t work = 0;
    while (sizes.size() >= 2 && sizes[sizes.size() - 2] <= 2 * sizes.back()) {
      const std::uint64_t merged = sizes[sizes.size() - 2] + sizes.back();
      work += merged;
      sizes.pop_back();
      sizes.back() = merged;
    }
    return work;
  }

  // Merges a level into an end's visited sets: the newest sets while one is
  // no more than twice the size of the one after it, so there are only a
  // few to look in (runs on one thread while the others expand).
  //
  // The stop token ends a merge (cleanup item 18.4: Pause and Abort waited
  // for it, minutes deep in a search): the set being made is let go, and
  // the two it was made of stay in the list, as they do when a merge fails.
  // The level is in all the same (it is the list's last set, or part of a
  // merge that was whole), only the list is longer than its rule keeps it:
  // a search saved so is carried on with it, and the next merges put the
  // rule right. A level that was to go in after this one never did:
  // restoreVisited puts it back when the search is carried on.
  VisitedEnd insertVisited(const SetPtr<Key>& newest, std::vector<SetPtr<Key>>& sets) {
    sets.push_back(newest);
    const bool watched = static_cast<bool>(search_.onVisitedMerge);
    while (sets.size() >= 2 && sets[sets.size() - 2]->size() <= 2 * sets.back()->size()) {
      // the two stay in the list until their merge is whole: a search that
      // fails or is stopped here is saved with what it has (run)
      const SetPtr<Key> a = sets[sets.size() - 2];
      const SetPtr<Key> b = sets.back();
      if (!a->reload() || !b->reload()) {
        store_.ioFailed();
        return VisitedEnd::Failed;
      }
      // one thread merges them while the others expand: compressed fast
      SetPtr<Key> m = store_.make(a->rawBytes() + b->rawBytes(), false, false);
      if (!m) {
        return VisitedEnd::Failed;
      }
      typename Set::Cursor ca(*a);
      typename Set::Cursor cb(*b);
      Key ka = 0;
      Key kb = 0;
      bool ha = ca.next(ka);
      bool hb = cb.next(kb);
      bool ok = true;
      // told as visitedWork counts it: the keys of both
      std::atomic<std::uint64_t>* tell =
          search_.phase != nullptr ? &search_.phase->visitedDone : nullptr;
      const std::uint64_t work = a->size() + b->size();
      std::uint64_t told = 0;
      std::uint64_t added = 0;
      bool stopped = false;
      while (ok && (ha || hb)) {
        ++added;
        if (tell != nullptr && (added & (kTellEvery - 1)) == 0) {
          tell->fetch_add(added - told, std::memory_order_relaxed);
          told = added;
        }
        // at the first key (a stop asked for before the merge began ends it
        // at once), then now and then; the tests' callback sees every key
        if (watched) {
          search_.onVisitedMerge(added);
        }
        if ((watched || (added & (kVisitedPollEvery - 1)) == 1) &&
            search_.stop.stopRequested()) {
          stopped = true;
          break;
        }
        if (!hb || (ha && ka < kb)) {
          ok = m->add(ka);
          ha = ca.next(ka);
        } else if (!ha || kb < ka) {
          ok = m->add(kb);
          hb = cb.next(kb);
        } else {
          ok = m->add(ka);
          ha = ca.next(ka);
          hb = cb.next(kb);
        }
      }
      if (stopped) {
        // m goes here, with its file when it has one: nothing names it
        tellLog(LogLevel::Debug,
                "A merge into the visited sets was stopped after " + std::to_string(added) +
                    " of " + std::to_string(work) + " arrangements: the sets stay as they were.");
        return VisitedEnd::Stopped;
      }
      if (!ok || ca.failed() || cb.failed() || !store_.finish(m)) {
        store_.ioFailed();
        return VisitedEnd::Failed;
      }
      if (tell != nullptr) {
        tell->fetch_add(work - std::min(work, told), std::memory_order_relaxed);
      }
      sets.resize(sets.size() - 2);
      sets.push_back(m);
    }
    // a level only kept for tracing the path needs no index till then
    for (Side* side : {&fwd_, &bwd_}) {
      for (auto& [level, set] : side->stored) {
        if (set.use_count() == 1) {
          set->release();
          store_.refresh(set);
        }
      }
    }
    return VisitedEnd::Whole;
  }

  // Keeps every other level kept for tracing back (the gaps are searched
  // when the path is traced): level 0 is a multiple of any interval.
  void thin() {
    interval_ *= 2;
    for (Side* side : {&fwd_, &bwd_}) {
      std::erase_if(side->stored, [&](const std::pair<unsigned int, SetPtr<Key>>& e) {
        return e.first % interval_ != 0;
      });
    }
  }

  // Bytes the levels kept for tracing back take on the search's disk (not
  // those moved to the offload folder).
  std::uint64_t storedDiskBytes() {
    std::uint64_t bytes = 0;
    for (Side* side : {&fwd_, &bwd_}) {
      for (const auto& [level, set] : side->stored) {
        if (!set->inMemory() && !store_.away(*set)) {
          bytes += set->bytes();
        }
      }
    }
    return bytes;
  }

  // The saved search this one was made from, which it deletes once it no
  // longer needs it (SavedSource::toFree), is the run's too: told
  // (solve.searchFolders).
  void useSource() {
    if (search_.folderUse != nullptr && source_.toFree && folder_.hasBase()) {
      search_.folderUse->see(SearchFolder(search_.workDir, source_.searchKey).place());
    }
  }

  // ---- The offload folder (SlideSettings::offload; decision 0050) ----

  // The search's folder in the offload folder, when its levels may go
  // there: a search that keeps every level, with a folder of its own, and
  // an offload folder that is there, on another disk. Told once why not.
  void offloadSetup() {
    const SlideOffload& o = search_.offload;
    if (o.readBytesPerSecond != 0 || o.readLatencyMs != 0) {
      throttle_ = std::make_unique<levels::ReadThrottle>(o.readBytesPerSecond, o.readLatencyMs);
    }
    // (a window's levels go only when the disk is full and that is asked
    // for: decision 0054)
    if (o.dir.empty() || (window_ != 0 && !o.whenFull) || !folder_.hasBase()) {
      return;
    }
    std::error_code ec;
    const std::filesystem::path base = std::filesystem::absolute(o.dir, ec);
    const auto off = [&](const std::string& why) {
      offloadStopped(why, LogLevel::Warning);
    };
    offloadPlace_ = base / folder_.place().filename();
    // the folder itself is never made here: a network share that is gone
    // leaves its mount point an empty folder of the computer's own disk
    if (ec || !std::filesystem::is_directory(base, ec)) {
      off("the offload folder " + base.string() +
          " is not there (a drive or network share that is not connected?)");
      return;
    }
    const std::filesystem::path work = folder_.place().parent_path();
    std::error_code wec;
    if (std::filesystem::is_directory(work, wec) && !o.sameDiskOk) {
      const std::optional<bool> same = sameDisk(base, work);
      if (same.value_or(std::filesystem::equivalent(base, work, wec))) {
        off("the offload folder " + base.string() + " is on the disk of the search's folder " +
            work.string() + ", where moving levels frees nothing (a network share that is not "
            "mounted leaves an empty folder of this disk in its place)");
        return;
      }
    }
    if (std::filesystem::equivalent(base, work, wec)) {
      off("the offload folder is the search's own folder");
      return;
    }
    // the limits there: as asked, else all but a reserve
    const std::optional<std::uint64_t> free = availableDiskBytes(base);
    offloadCap_ = o.maxBytes != 0 ? o.maxBytes : std::numeric_limits<std::uint64_t>::max();
    if (o.maxPercent > 0) {
      if (const std::optional<std::uint64_t> size = diskCapacityBytes(base)) {
        offloadCap_ = std::min(offloadCap_, static_cast<std::uint64_t>(
                                                static_cast<double>(*size) * o.maxPercent / 100));
      }
    }
    offloadReserve_ = o.minFree != 0
                          ? o.minFree
                          : std::max<std::uint64_t>(2000000000ULL, free.value_or(0) / 20);
    offloadFreeAtStart_ = free;
    offloadOn_ = true;
    // the run's from now on, made yet or not (solve.searchFolders)
    if (search_.folderUse != nullptr && !offloadHeld_) {
      search_.folderUse->hold(offloadPlace_, true);
      offloadHeld_ = true;
    }
    tellLog(LogLevel::Debug,
            (window_ != 0
                 ? "When the search's disk has no room for the next level, the window's older "
                   "levels go to " + offloadPlace_.string() +
                       " and are read there; there they may take "
                 : "The levels kept for tracing the path back go to " + offloadPlace_.string() +
                       " once they are " + std::to_string(kOffloadKeepNewest) +
                       " levels old; there they may take ") +
                (offloadCap_ == std::numeric_limits<std::uint64_t>::max()
                     ? std::string("the disk")
                     : bytesText(offloadCap_)) +
                " and leave " + bytesText(offloadReserve_) + " free (free there now " +
                (free ? bytesText(*free) : std::string("unknown")) + ").");
  }

  // No more levels go to the offload folder in this run, and why (told
  // once, at `level`).
  void offloadStopped(const std::string& why, LogLevel level) {
    offloadOn_ = false;
    if (search_.offloadStoppedWhy.empty()) {
      search_.offloadStoppedWhy = why;
      tellLog(level, "No levels are moved to the offload folder: " + why +
                         ". They stay in the search's own folder.");
    }
  }

  // Whether a level an end keeps may go to the offload folder now: a file
  // of the search's folder, old enough, read by nothing as the search goes
  // on (not a visited set, nor a level waiting to become one), and not
  // being copied already.
  bool offloadable(const Side& side, unsigned int level, const SetPtr<Key>& set) const {
    return set && !set->inMemory() && !store_.away(*set) &&
           level + kOffloadKeepNewest <= side.depth && set != side.cur && set != side.prev &&
           set != side.pending && std::ranges::find(side.visited, set) == side.visited.end() &&
           !moving_.contains(set.get());
  }

  // Hands the mover the levels that may go, the oldest first, while the
  // offload folder has room for them.
  void offloadQueue() {
    if (!offloadOn_) {
      return;
    }
    for (int level = 0;; level++) {
      bool any = false;
      for (Side* side : {&fwd_, &bwd_}) {
        for (const auto& [l, set] : side->stored) {
          if (l != static_cast<unsigned int>(level)) {
            continue;
          }
          any = true;
          if (!offloadable(*side, l, set)) {
            continue;
          }
          if (!offloadRoom(set->bytes())) {
            return;
          }
          if (!offloadFolderMade()) {
            return;
          }
          makeMover();
          const std::uint64_t id = nextJob_++;
          const std::filesystem::path to = offloadPlace_ / set->path().filename();
          moving_.emplace(set.get(), id);
          jobs_.emplace(id, OffloadJob{set, to, nullptr});
          mover_->add({id, set->path(), to, set->bytes()});
        }
      }
      // every level kept is below the deepest end's depth
      if (!any && static_cast<unsigned int>(level) > std::max(fwd_.depth, bwd_.depth)) {
        return;
      }
    }
  }

  // Whether `bytes` more fit the offload folder's limits, with what is
  // being copied there.
  bool offloadRoom(std::uint64_t bytes) {
    const std::uint64_t coming = (mover_ ? mover_->pendingBytes() : 0) + bytes;
    const std::uint64_t there = store_.offloadUsed();
    // the free space there as the mover last read it (never read here, on
    // the search's thread: a network share that hangs would hold it up), or
    // as it was at the start, less what was moved since
    std::optional<std::uint64_t> free = mover_ ? mover_->lastFree() : std::nullopt;
    if (!free && offloadFreeAtStart_) {
      free = *offloadFreeAtStart_ - std::min(*offloadFreeAtStart_, search_.offloadedBytes);
    }
    const bool room = there + coming <= offloadCap_ &&
                      (!free || *free >= offloadReserve_ + coming);
    if (!room && !offloadFullTold_) {
      offloadFullTold_ = true;
      tellLog(LogLevel::Info, "The offload folder " + offloadPlace_.parent_path().string() +
                                  " is full for this search (" + bytesText(there) +
                                  " of its levels there, free " +
                                  (free ? bytesText(*free) : std::string("unknown")) +
                                  "): the older levels stay in the search's folder for now.");
    }
    if (room) {
      offloadFullTold_ = false;
    }
    return room;
  }

  // The copies done take the place of their levels' files: each level is
  // read in the offload folder from now on, and the file it was in goes,
  // at once or, when the last save names it, after the next save. A copy
  // that failed stops the moves for the run (the search goes on, its
  // levels in its own folder). True when a file was taken over.
  bool offloadCommit() {
    if (!mover_) {
      return false;
    }
    bool took = false;
    for (OffloadMover::Done& d : mover_->take()) {
      const auto it = jobs_.find(d.id);
      if (it == jobs_.end()) {
        continue;
      }
      SetPtr<Key> set = it->second.set.lock();
      const std::filesystem::path to = it->second.to;
      jobs_.erase(it);
      if (set) {
        moving_.erase(set.get());
      } else {
        std::erase_if(moving_, [&](const auto& e) { return e.second == d.id; });
      }
      if (!d.error.empty()) {
        offloadStopped("a level could not be copied there: " + d.error, LogLevel::Warning);
        continue;
      }
      // (a window's level that left the window meanwhile is held by the
      // job alone: it goes, its file here with it)
      if (set && window_ != 0 && !inWindow(set)) {
        set.reset();
      }
      if (!set || set->inMemory() || store_.away(*set)) {
        // the level went meanwhile (thinned out, or out of the window): so
        // does its copy, deleted by the mover
        mover_->remove(to);
        continue;
      }
      const std::filesystem::path from = set->path();
      // a window's level is read again at once: its index stays (decision 0054)
      set->relocate(to, window_ != 0);
      placeAway(set);
      store_.refresh(set);
      took = true;
      search_.offloadedFiles++;
      search_.offloadedBytes += d.bytes;
      if (std::ranges::find(pinned_, set) != pinned_.end()) {
        unlinkAfterSave_.push_back(from);
      } else {
        std::error_code ec;
        std::filesystem::remove(from, ec);
      }
    }
    return took;
  }

  // Whether a set is one of a window's levels now (decision 0054).
  [[nodiscard]] bool inWindow(const SetPtr<Key>& set) const {
    for (const Side* side : {&fwd_, &bwd_}) {
      if (set == side->cur || set == side->prev ||
          std::ranges::any_of(side->stored, [&](const auto& e) { return e.second == set; })) {
        return true;
      }
    }
    return false;
  }

  // A set whose file is in the offload folder now (moved, or taken up so
  // by a search carried on): its reads paced as over the network when the
  // A/B switch asks; a window's level also read in large pieces, and held
  // in awaySets_ so that the mover deletes its file there (decision 0054).
  void placeAway(const SetPtr<Key>& set) {
    set->setThrottle(throttle_.get());
    if (window_ != 0) {
      set->setReadAhead(kOffloadReadAhead);
      if (std::ranges::find(awaySets_, set) == awaySets_.end()) {
        awaySets_.push_back(set);
      }
    }
  }

  // The window's levels in the offload folder that nothing else holds any
  // more (they left the window, and no save names them) are deleted there
  // by the mover, never on the search's thread (decision 0054).
  void offloadSweep() {
    std::erase_if(awaySets_, [&](SetPtr<Key>& set) {
      if (set.use_count() != 1) {
        return false;
      }
      if (!set->inMemory()) {
        const std::filesystem::path file = set->path();
        set->keepFile();
        if (offloadEnded_) {
          // the run's end: nothing waits for it any more
          std::error_code ec;
          std::filesystem::remove(file, ec);
        } else {
          makeMover();
          mover_->remove(file);
        }
      }
      return true;
    });
  }

  // The room the local disk lacks for the making of a level that needs
  // `need` there: over the disk the search may take, or under the free
  // space it leaves (the reserve, and what memory holds, which a save
  // writes). 0 when it has room.
  std::uint64_t roomLacking(std::uint64_t need) {
    const std::pair<std::uint64_t, std::uint64_t> now = store_.used();
    std::uint64_t lack = now.second + need > disk_.bytes ? now.second + need - disk_.bytes : 0;
    if (const std::optional<std::uint64_t> free = freeDisk()) {
      const std::uint64_t want = reserve() + now.first + need;
      lack = std::max(lack, want > *free ? want - *free : 0);
    }
    return lack;
  }

  // The window's levels that may go to the offload folder (decision 0054),
  // the first to go first: each end's levels before its newest, on the
  // search's disk and not being copied; never an end's newest level (the
  // next level's frontier, expanded once a pass, nor the other end's, the
  // frontier after it). The stored levels, read once more, before the
  // levels before the newest, read twice more; the larger first. With
  // `ahead` (moves begun for the level after the next) not the levels that
  // leave the window as the next level is made: they free their room then
  // anyway.
  std::vector<SetPtr<Key>> windowMovable(bool ahead = false) const {
    std::vector<std::pair<int, SetPtr<Key>>> out;
    // the end whose level is made next, as the loop picks it
    const Side& next = (bidirectional_ && bwd_.cur && fwd_.cur && bwd_.cur->size() < fwd_.cur->size())
                           ? bwd_
                           : fwd_;
    const auto take = [&](const SetPtr<Key>& set, int rank) {
      if (set && !set->inMemory() && !store_.away(*set) && set != fwd_.cur && set != bwd_.cur &&
          !moving_.contains(set.get()) &&
          std::ranges::none_of(out, [&](const auto& e) { return e.second == set; })) {
        out.emplace_back(rank, set);
      }
    };
    for (const Side* side : {&fwd_, &bwd_}) {
      for (const auto& [level, set] : side->stored) {
        if (!ahead || side != &next || level + window_ > side->depth + 1) {
          take(set, 0);
        }
      }
      take(side->prev, 1);
    }
    std::ranges::stable_sort(out, [](const auto& a, const auto& b) {
      return a.first != b.first ? a.first < b.first : a.second->bytes() > b.second->bytes();
    });
    std::vector<SetPtr<Key>> sets;
    sets.reserve(out.size());
    for (auto& e : out) {
      sets.push_back(std::move(e.second));
    }
    return sets;
  }

  // The bytes of the window's levels windowMovable would hand over.
  std::uint64_t windowMovableBytes() const {
    std::uint64_t bytes = 0;
    for (const SetPtr<Key>& set : windowMovable()) {
      bytes += set->bytes();
    }
    return bytes;
  }

  // Hands the mover a window's levels until those being copied come to
  // `lack` bytes, while the offload folder has room for them (`ahead`:
  // see windowMovable).
  void queueWindow(std::uint64_t lack, bool ahead = false) {
    if (!offloadOn_ || window_ == 0) {
      return;
    }
    std::uint64_t coming = mover_ ? mover_->pendingBytes() : 0;
    for (const SetPtr<Key>& set : windowMovable(ahead)) {
      if (coming >= lack) {
        return;
      }
      if (!offloadRoom(set->bytes()) || !offloadFolderMade()) {
        return;
      }
      makeMover();
      const std::uint64_t id = nextJob_++;
      const std::filesystem::path to = offloadPlace_ / set->path().filename();
      moving_.emplace(set.get(), id);
      jobs_.emplace(id, OffloadJob{set, to, set});
      mover_->add({id, set->path(), to, set->bytes()});
      coming += set->bytes();
    }
  }

  // The mover, made with the first copy or delete it is handed.
  void makeMover() {
    if (!mover_) {
      mover_ = std::make_unique<OffloadMover>(
          search_.offload.bytesPerSecond, search_.offload.pace == OffloadPace::WhenWaited);
    }
  }

  // SlideOffload::pace's EachLevel (a test switch): every copy handed to
  // the mover done, and in its level's place, before the next level.
  void offloadDrain() {
    while (mover_ && mover_->waitDone(search_.stop)) {
      (void)offloadCommit();
    }
  }

  // The search's folder in the offload folder, made the first time a level
  // goes there; false (the moves stopped for the run) when it cannot be.
  bool offloadFolderMade() {
    if (offloadMade_) {
      return true;
    }
    std::error_code ec;
    std::filesystem::create_directory(offloadPlace_, ec);
    if (!std::filesystem::is_directory(offloadPlace_, ec)) {
      offloadStopped("its folder " + offloadPlace_.string() + " could not be made" +
                         (ec ? " (" + ec.message() + ")" : std::string()),
                     LogLevel::Warning);
      return false;
    }
    offloadMade_ = true;
    return true;
  }

  // The files of moved levels that the last save named: the save that
  // names their copies has been written, so they go.
  void offloadUnlink() {
    std::error_code ec;
    for (const std::filesystem::path& p : unlinkAfterSave_) {
      std::filesystem::remove(p, ec);
    }
    unlinkAfterSave_.clear();
  }

  // Between two levels, while the search's disk is short (`short` says),
  // the search waits for the copies to the offload folder, which give that
  // room back (a save first where the files they replace are ones the last
  // save names), `queue` handing the mover more as it goes. Told as the
  // Offload phase. False when a stop came, or a save failed (`saveBroke`).
  template <class Short, class Queue>
  bool offloadWait(Short isShort, Queue queue, SaveCadence& saves, bool& saveBroke) {
    saveBroke = false;
    if (offloadPlace_.empty() || !isShort()) {
      return true;
    }
    const auto began = std::chrono::steady_clock::now();
    // told as the bytes moved since the wait began, of what was to go then
    const std::uint64_t movedBefore = search_.offloadedBytes;
    bool told = false;
    for (;;) {
      (void)offloadCommit();
      if (told && search_.phase != nullptr) {
        search_.phase->done.store(search_.offloadedBytes - movedBefore, std::memory_order_relaxed);
      }
      if (!unlinkAfterSave_.empty() && search_.autosave) {
        const auto saveBegan = SaveCadence::Clock::now();
        if (!saveState(nullptr, true)) {
          saveBroke = true;
          return false;
        }
        saves.saved(saveBegan);
        (void)takeSaveSoon();
      }
      if (!isShort()) {
        break;
      }
      queue();
      if (!mover_ || mover_->pending() == 0) {
        break;
      }
      if (!told) {
        told = true;
        tellLog(LogLevel::Info,
                "The search's disk is short of room: it waits for its older levels to be moved "
                "to the offload folder (" + bytesText(mover_->pendingBytes()) + " to go).");
      }
      if (search_.phase != nullptr && search_.phase->phase.load() != SlidePhase::Offload) {
        search_.phase->begin(SlidePhase::Offload, mover_->pendingBytes());
      }
      if (!mover_->waitDone(search_.stop)) {
        if (search_.stop.stopRequested()) {
          break;
        }
      }
    }
    const auto waited = std::chrono::steady_clock::now() - began;
    if (told) {
      search_.offloadWaitMs += static_cast<std::uint64_t>(
          std::chrono::duration_cast<std::chrono::milliseconds>(waited).count());
      tellLog(LogLevel::Info, "Waited " + secondsText(waited) +
                                  " for the moves to the offload folder" +
                                  (isShort() ? ", and the disk is still short of room."
                                             : ": the search goes on."));
    }
    if (search_.phase != nullptr) {
      search_.phase->end();
    }
    return !search_.stop.stopRequested();
  }

  // The run ends: the copies done take their levels' places (not for an
  // abort, which throws everything away), the rest are dropped.
  void offloadFinish(bool abort) {
    offloadEnded_ = true;
    if (!mover_) {
      return;
    }
    mover_->cancel();
    if (!abort) {
      (void)offloadCommit();
    }
    // the copies dropped hold their levels no longer
    jobs_.clear();
    moving_.clear();
    mover_->drainRemoves();
    mover_.reset();
  }

  // The bytes of the levels a search that keeps every level could move to
  // the offload folder now (offloadable, in the folder's absence too).
  std::uint64_t keptMovableBytes() const {
    std::uint64_t bytes = 0;
    for (const Side* side : {&fwd_, &bwd_}) {
      for (const auto& [level, set] : side->stored) {
        if (offloadable(*side, level, set)) {
          bytes += set->bytes();
        }
      }
    }
    return bytes;
  }

  // The search stops before the level after `next` (of `side`) for the
  // disk: SlideSearch::diskStop says why and whether the offload folder
  // would let it go on (decision 0054). `need` is what making that level
  // takes in `parts`; byLimit, held by the disk the search may take, else
  // by `free`, the space free there; `used` what the sets take.
  void noteDiskStop(const Side& side, const Set& next, std::uint64_t need, unsigned int parts,
                    bool byLimit, std::pair<std::uint64_t, std::uint64_t> used,
                    std::optional<std::uint64_t> free) {
    SlideDiskStop d;
    d.byLimit = byLimit;
    d.needBytes = byLimit ? need : reserve() + used.first + need;
    d.freeBytes = byLimit ? (disk_.bytes > used.second ? disk_.bytes - used.second : 0)
                          : free.value_or(0);
    d.movableBytes = window_ != 0 ? windowMovableBytes() : keptMovableBytes();
    // the most parts the level may be made in once levels have moved
    const unsigned int most = search_.parts != 0 ? parts : kSlideAutoParts;
    d.offloadHelps = !offloadOn_ && search_.offloadStoppedWhy.empty() && d.movableBytes > 0 &&
                     d.movableBytes >= roomLacking(nextLevelNeed(side, next, most));
    search_.diskStop = d;
  }

  // Takes note of what the making of a level of `level` bytes on the disk
  // took there at its most (`work`, the level itself among it): the
  // greatest of the last few levels, for each byte of the level, is what
  // the next is taken to need. A search from both ends alternates, and its
  // ends differ; a level's runs are fewer the more of the level fits in
  // memory: so not the last level alone.
  //
  // A level made in `parts` passes (step) took, at its most, the level and
  // one pass's share of the runs: the ratio kept is what one pass would
  // have taken, the share of the runs times the passes, so that levels made
  // in any number of passes are measured alike. But a pass's runs may fit
  // the memory where the whole level's would not, and then say too little
  // of a level made in fewer passes: a level made in parts never lowers
  // what the levels before it said (it may raise it), so that a search
  // whose parts are left to the disk does not go back to fewer on the word
  // of the parts themselves. Of a search that keeps every level, the merge
  // into the visited sets beside the first pass (`merge`, what
  // visitedMergeBytes took it to need) is the same in any number of passes:
  // its share is not multiplied with the runs'.
  void noteWork(std::uint64_t level, std::uint64_t work, unsigned int parts,
                std::uint64_t merge = 0) {
    if (level < search_.measureLevelBytes || level == 0) {
      return;
    }
    double ratio = static_cast<double>(work) / static_cast<double>(level);
    if (parts > 1) {
      const double merged =
          std::min(static_cast<double>(merge) / static_cast<double>(level), std::max(ratio - 1, 0.0));
      ratio = 1 + std::max(ratio - 1 - merged, 0.0) * parts + merged;
      if (workMeasured_) {
        ratio = std::max(ratio, workRatio_);
      }
    }
    workRatios_[workLevels_++ % workRatios_.size()] = ratio;
    const std::size_t have = std::min<std::size_t>(workLevels_, workRatios_.size());
    workRatio_ = *std::max_element(workRatios_.begin(),
                                   workRatios_.begin() + static_cast<std::ptrdiff_t>(have));
    workMeasured_ = true;
  }

  // The disk the level after `next` may take as it is made: nothing
  // measured yet, kLevelWorkRatio times this level's bytes, as the search
  // always took it to be; else the measured ratio with its margin, at
  // least twice the level (the parts and their join), times the bytes the
  // level to come is expected to have, growing as this one grew on the
  // one before.
  //
  // Made in `parts` passes (step) it takes the level itself and one pass's
  // share of the rest (the runs): of the ratio, what is over the level
  // divided by the passes, and at least the level and a pass's share of it
  // again.
  //
  // A search that keeps every level merges the levels waiting to go into
  // its visited sets beside the level's first pass (insertVisited), which
  // passes do not divide: where that merge is to come (visitedMergeBytes),
  // the need is at least the level, the merge and a pass's share of what
  // the level made at once takes beyond the two; and made at once, at least
  // the level and the merge.
  std::uint64_t nextLevelNeed(const Side& side, const Set& next, unsigned int parts = 1) const {
    const auto level = static_cast<double>(next.bytes());
    const auto share = [parts](double ratio) { return 1 + std::max(ratio - 1, 0.0) / parts; };
    double growth = 1;
    if (workMeasured_ && side.prev && side.prev->size() != 0) {
      growth = std::clamp(
          static_cast<double>(next.size()) / static_cast<double>(side.prev->size()), 1.0, 4.0);
    }
    const auto need = [&](unsigned int passes) {
      if (!workMeasured_) {
        return static_cast<std::uint64_t>(
            (passes <= 1 ? kLevelWorkRatio : share(kLevelWorkRatio)) * level);
      }
      const double perByte =
          passes <= 1 ? std::max(2.0, workRatio_ * kLevelWorkMargin)
                      : std::max(1 + 1.0 / passes, share(workRatio_) * kLevelWorkMargin);
      return static_cast<std::uint64_t>(perByte * growth * level);
    };
    const std::uint64_t inParts = need(parts);
    const std::uint64_t merge = visitedMergeBytes();
    if (merge == 0) {
      return inParts;
    }
    const auto grown = static_cast<std::uint64_t>(growth * level);
    const std::uint64_t whole = need(1);
    const std::uint64_t rest = whole > grown + merge ? whole - grown - merge : 0;
    return std::max(inParts, grown + merge + rest / std::max(parts, 1U));
  }

  // The disk the merge into an end's visited sets of the level waiting to
  // go in (Side::pending; insertVisited, beside the next level's first pass)
  // may take beyond what is there before, the larger of the two ends' (one
  // merges after the other): the set its last merge makes, whose inputs
  // stay until it is whole (and those the last save names, until the next
  // save), and the level once more. 0 where nothing waits, or it goes in
  // without a merge.
  [[nodiscard]] std::uint64_t visitedMergeBytes() const {
    std::uint64_t most = 0;
    for (const Side* side : {&fwd_, &bwd_}) {
      if (!side->pending) {
        continue;
      }
      // the sets' sizes, which decide the merges, and their bytes
      std::vector<std::pair<std::uint64_t, std::uint64_t>> sets;
      sets.reserve(side->visited.size() + 1);
      for (const SetPtr<Key>& set : side->visited) {
        sets.emplace_back(set->size(), set->bytes());
      }
      sets.emplace_back(side->pending->size(), side->pending->bytes());
      std::uint64_t made = 0;
      while (sets.size() >= 2 && sets[sets.size() - 2].first <= 2 * sets.back().first) {
        const std::pair<std::uint64_t, std::uint64_t> last = sets.back();
        sets.pop_back();
        sets.back().first += last.first;
        sets.back().second += last.second;
        made = sets.back().second;
      }
      if (made != 0) {
        most = std::max(most, made + side->pending->bytes());
      }
    }
    return most;
  }

  // The free space the search leaves on its disk: its reserve, or the
  // least free space asked for (SlideSettings::diskMinFree) where more.
  [[nodiscard]] std::uint64_t reserve() const {
    return std::max(search_.diskReserve, search_.diskMinFree);
  }

  // The space free on the disk the search writes to, when it can be told
  // (for the tests, a disk of SlideSearch::pretendDiskBytes that holds the
  // search's files alone).
  std::optional<std::uint64_t> freeDisk() {
    std::optional<std::uint64_t> free = availableDiskBytes(folder_.dir);
    const std::uint64_t held = store_.used().second;
    if (free) {
      freeSeen_ = std::pair{*free, held};
    }
    if (free && search_.pretendDiskBytes != 0) {
      free = std::min(*free, search_.pretendDiskBytes - std::min(search_.pretendDiskBytes, held));
    }
    return free;
  }

  // The space free on the disk as freeDisk last found it, less what the
  // search's own files have taken since (more where they gave room back):
  // no new question to the system, which on macOS is slow (it asks what
  // could be purged) and is asked between every two levels already. Asked
  // afresh when nothing was seen yet.
  std::optional<std::uint64_t> freeDiskSeen() {
    if (!freeSeen_) {
      return freeDisk();
    }
    const std::uint64_t held = store_.used().second;
    const auto [seen, heldThen] = *freeSeen_;
    std::uint64_t free = seen + heldThen > held ? seen + heldThen - held : 0;
    if (search_.pretendDiskBytes != 0) {
      free = std::min(free, search_.pretendDiskBytes - std::min(search_.pretendDiskBytes, held));
    }
    return free;
  }

  // The passes the level after side.cur is made in (SlideSettings::parts):
  // as many as asked for; or, left to the disk (0), the fewest whose need
  // (nextLevelNeed, beside the reserve and what a save writes) the disk has
  // free, kSlideAutoParts when none has: one while the search has no files
  // or the disk has room. Every search, the one that keeps every level too
  // (its need counts the merge into its visited sets: nextLevelNeed).
  unsigned int partsFor(const Side& side) {
    if (search_.parts != 0) {
      return std::min(search_.parts, kSlideMaxParts);
    }
    if (folder_.dir.empty() || !side.cur) {
      return 1;
    }
    const std::uint64_t held = reserve() + store_.used().first;
    // twice the room the level made at once needs, as last seen: one part,
    // with no new question to the system; else the free space as it is now
    if (const std::optional<std::uint64_t> seen = freeDiskSeen();
        !seen || *seen >= held + 2 * nextLevelNeed(side, *side.cur, 1)) {
      return 1;
    }
    const std::optional<std::uint64_t> free = freeDisk();
    if (!free) {
      return 1;
    }
    unsigned int parts = 1;
    while (parts < kSlideAutoParts && *free < held + nextLevelNeed(side, *side.cur, parts)) {
      parts++;
    }
    return parts;
  }

  // A level of `side` the disk has it make in `parts` passes (parts left to
  // the disk, more than one): told in the log, the price being time (a pass
  // a whole expansion), and to SlideSearch::partsTell while it is made.
  void tellParts(const Side& side, unsigned int parts) {
    if (search_.parts != 0 || parts <= 1) {
      return;
    }
    const std::uint64_t free = freeDisk().value_or(0);
    const std::uint64_t need = reserve() + store_.used().first + nextLevelNeed(side, *side.cur, 1);
    const unsigned int level = side.depth + 1;
    const bool goalEnd = &side == &bwd_;
    tellLog(LogLevel::Info,
            std::string("The ") + (goalEnd ? "goal" : "start") + " end's level " +
                std::to_string(level) + " is made in " + std::to_string(parts) +
                " parts: the disk is tight (" + bytesText(free) + " free, and made at once it "
                "may need " + bytesText(need) + " with what the search holds). Each part works "
                "out the level's moves again, so it takes about " + std::to_string(parts) +
                " times as long.");
    if (search_.partsTell != nullptr) {
      search_.partsTell->begin(goalEnd ? 1 : 0, level, parts, free, need);
    }
  }

  // The sets in memory not worked on, as evict would write them: their
  // bytes, the largest first, until the sets take half the memory they may.
  std::uint64_t evictBytes() {
    std::vector<std::uint64_t> sizes;
    std::set<const Set*> seen;
    for (Side* side : {&fwd_, &bwd_}) {
      for (auto& [level, set] : side->stored) {
        if (set->inMemory() && set != side->cur && set != side->prev &&
            seen.insert(set.get()).second) {
          sizes.push_back(set->bytes());
        }
      }
      for (SetPtr<Key>& set : side->visited) {
        if (set->inMemory() && seen.insert(set.get()).second) {
          sizes.push_back(set->bytes());
        }
      }
    }
    std::sort(sizes.begin(), sizes.end(), std::greater<>());
    std::uint64_t used = store_.used().first;
    std::uint64_t bytes = 0;
    for (const std::uint64_t b : sizes) {
      if (used <= store_.setCap() / 2) {
        break;
      }
      bytes += b;
      used -= std::min(used, b);
    }
    return bytes;
  }

  // In-memory sets no longer worked on are written to files while the
  // sets take more than half the memory they may, so that the next level
  // has room (at a level's end, on one thread).
  bool evict() {
    bool told = false;
    for (;;) {
      if (store_.used().first <= store_.setCap() / 2) {
        return true;
      }
      // nowhere to write: the sets stay where they are
      if (!folder_.open()) {
        return true;
      }
      // told once: the bytes over the half, as the largest sets go first
      if (search_.phase != nullptr && !told) {
        search_.phase->begin(SlidePhase::Writing, evictBytes());
        told = true;
      }
      SetPtr<Key>* largest = nullptr;
      for (Side* side : {&fwd_, &bwd_}) {
        for (auto& [level, set] : side->stored) {
          if (set->inMemory() && set != side->cur && set != side->prev &&
              (largest == nullptr || set->bytes() > (*largest)->bytes())) {
            largest = &set;
          }
        }
        for (SetPtr<Key>& set : side->visited) {
          if (set->inMemory() && (largest == nullptr || set->bytes() > (*largest)->bytes())) {
            largest = &set;
          }
        }
      }
      if (largest == nullptr) {
        return true;
      }
      const Set* was = largest->get();
      if (!store_.toFile(*largest, search_.phase != nullptr ? &search_.phase->done : nullptr)) {
        return false;
      }
      // the same set may stand in a stored list and in the visited sets
      forEachLiveSet([&](SetPtr<Key>& set) {
        if (set.get() == was) {
          set = *largest;
        }
      });
    }
  }

  // What the moves at the meeting of a search carried on as the relaxed
  // puzzle's say (docs/SLIDE-RELAXED-SWITCH-PLAN.md, C4): they are no more
  // than the board's fewest and no fewer than the relaxed puzzle's, of
  // which they are not said to be the fewest.
  [[nodiscard]] std::string carriedMovesText() const {
    return "the board's goal is at least " +
           std::to_string(std::uint64_t{fwd_.depth} + bwd_.depth) +
           " moves from its start: the search was carried on as the relaxed puzzle's from a "
           "search of the board (the start end from " +
           std::to_string(fwd_.carriedFrom) + " moves deep, the goal end from " +
           std::to_string(bwd_.carriedFrom) +
           "), so the relaxed puzzle's own fewest moves may be fewer still";
  }

  // What a search with a window of levels says of its path as its ends meet.
  [[nodiscard]] std::string meetingPathText() const {
    return search_.meetingOnly ? "With a window of levels there is no path to give."
                               : "The path is made of two halves that join at the arrangement "
                                 "they met at.";
  }

  // The first level of an end carried on as the relaxed puzzle's found an
  // arrangement in its guard level that no newer level holds (step's
  // Guard): the levels taken along may be too few, and older ones, which
  // this search does not have, may hold more, which it would take for new
  // and search again. The search ends before the level is kept: it is not
  // saved, its folder goes (run), and the saved search it was made from
  // is as it was, to be carried on again with a level more.
  SlideOutcome guardRefused(const WallLook& look, const SlideWallRepeats& found) {
    const SlideWallLevel& guard = found.levels.back();
    const std::size_t looked = found.levels.size() + 2;
    guardRefused_ = true;
    search_.fromSavedRefused = true;
    search_.savedUnread = true;
    const std::string what =
        "found " + std::to_string(guard.twoWay + guard.oneWay) +
        (guardPartial_ ? " or more arrangements"
         : guard.twoWay + guard.oneWay == 1 ? " arrangement"
                                            : " arrangements") +
        " of the first level it made at the " + (found.goalEnd ? "goal" : "start") +
        " end in level " + std::to_string(guard.level) + " of that search and in no newer one: "
        "the oldest of the " + std::to_string(looked) + " levels the level was looked up in (" +
        std::to_string(found.cut) + " down to " + std::to_string(guard.level) +
        "), a guard that should hold none (a first level comes back to " +
        std::to_string(look.back) + " levels). Older levels, which were not taken along, may "
        "hold more, and those would be searched again.";
    // (made by the later relaxed switch: from a saved search with a window,
    // which has no older levels to take along either)
    const unsigned int fromWindow =
        source_.toFree && source_.window != 0 ? source_.window : search_.convertedWindow;
    if (fromWindow != 0) {
      search_.error = "The search carried on as the relaxed puzzle's from a saved search that keeps "
                      "only its newest " + std::to_string(fromWindow) + " levels " + what +
                      " The carried-on search in " + folder_.place().string() +
                      " is deleted, and the saved search it was made from is kept as it is: it "
                      "has no older levels to take along, so carry it on as it is, not as the "
                      "relaxed puzzle's.";
      return SlideOutcome::Disk;
    }
    search_.error = "The search carried on as the relaxed puzzle's from a saved search that keeps "
                    "every level " + what + " The carried-on search in " +
                    folder_.place().string() + " is deleted";
    if (sourceCut()) {
      // A saved search cut for this switch has no older levels to take
      // along (SlideSettings::freeDisk): findSlidePath carries it on as the
      // board's own window instead (searchTables), and frees nothing more.
      search_.boardWindowWhy = "the first level made as the relaxed puzzle's " + what;
      search_.error += ", and the saved search it was made from, cut to free its disk, is kept as "
                       "the cut left it: it cannot take more levels along, so it is carried on as "
                       "the board's own search with a window of levels, not as the relaxed "
                       "puzzle's.";
      return SlideOutcome::Disk;
    }
    search_.error += ", and the saved search it was made from is kept as it is: carry it on again "
                     "with --slide-wall-extra " +
                     std::to_string(looked - look.back + 1) + ", one level more at each end.";
    return SlideOutcome::Disk;
  }

  // The edge count so far to SlideSearch::windowEdgeTell, of a search with
  // a window whose oldest level is its edge (kSlideEdgeWindow or more).
  void tellEdge() const {
    if (search_.windowEdgeTell != nullptr && window_ >= kSlideEdgeWindow) {
      search_.windowEdgeTell->tell(window_, search_.windowEdgeRepeats);
    }
  }

  // Whether the saved search this one was made from (source_, or this run's
  // switch: SlideSearch::cutFrom) was cut for it (SlideSettings::freeDisk).
  // A search made from a cut search names it as source_ whatever keepSaved
  // says (windowFromSaved, takeUpSource), so a later run knows it too until
  // it is deleted, and then no guard looks any more (each end's first level
  // is kept by then: sourceDue).
  [[nodiscard]] bool sourceCut() const {
    if (!source_.toFree) {
      return !search_.cutFrom.empty();
    }
    SavedSearch st;
    return readState(SearchFolder(search_.workDir, source_.searchKey).place(), st, false) &&
           st.cutForSwitch;
  }

  // The main loop: a level at a time, from the narrower end.
  SlideOutcome loop(std::vector<Key>& chain) {
    const auto started = std::chrono::steady_clock::now();
    SaveCadence saves(std::chrono::seconds(search_.autosaveFloorSeconds), started);
    // (a window of levels has no levels to trace a path back from the goal
    // through: the goal end begins with the first level, whatever is asked)
    const std::uint64_t meetFrom = window_ != 0             ? kNestedMeetFrom
                                   : search_.meetFrom != 0 ? search_.meetFrom
                                   : s_.nested             ? kNestedMeetFrom
                                                           : kDefaultMeetFrom;
    const auto depthNow = [&]() { return std::uint64_t{fwd_.depth} + bwd_.depth; };
    if (search_.depthProgress != nullptr) {
      search_.depthProgress->store(depthNow(), std::memory_order_relaxed);
    }
    // the moves are told from here on (SlideMoveTell), with the depth; the
    // same search carried on where it stood is told as it was
    if (search_.moveTell != nullptr) {
      search_.moveTell->searching(true, depthNow(), searchKey_);
    }
    if (search_.onDepth) {
      search_.onDepth(depthNow());
    }
    // A depth limit (SlideSearch::maxDepth) stops the search before a level
    // that would pass it, between two levels as a save point does; a search
    // carried on at its limit stops before it searches anything.
    const auto atMaxDepth = [&]() {
      if (search_.maxDepth == 0 || depthNow() < search_.maxDepth) {
        return false;
      }
      tellLog(LogLevel::Info, "The search reached its depth limit of " +
                                  std::to_string(search_.maxDepth) + " moves (the start end " +
                                  std::to_string(fwd_.depth) + ", the goal end " +
                                  std::to_string(bwd_.depth) + "): it stops here.");
      return true;
    };
    // the edge count so far (a search carried on, its saved count)
    tellEdge();
    if (atMaxDepth()) {
      return SlideOutcome::Stopped;
    }
    for (;;) {
      // the move expanded next is told by the arrangements it visits
      if (search_.phase != nullptr) {
        search_.phase->end();
      }
      if (search_.stop.stopRequested()) {
        return SlideOutcome::Stopped;
      }
      // A search carried on as the relaxed puzzle's from one that keeps
      // every level, no level made since (each end stands at its cut): the
      // ends may hold an arrangement in common already, which is a meeting
      // at their depths (commonAtCuts). Looked for here and never again
      // once a level is made: nothing says it was looked for but the ends
      // standing at their cuts, so a search stopped before its first level
      // is whole looks again when it is carried on, through the same
      // levels (the state is as it was), and finds the same.
      if (bidirectional_ && carried() && fwd_.depth == fwd_.carriedFrom &&
          bwd_.depth == bwd_.carriedFrom) {
        std::optional<Key> common;
        switch (commonAtCuts(common)) {
          case StepEnd::Stopped:
            return SlideOutcome::Stopped;
          case StepEnd::Failed:
            return failed();
          default:
            break;
        }
        if (common) {
          metAt_ = s_.decode(*common);
          search_.meeting = meetingAt(metAt_);
          tellLog(LogLevel::Info,
                  "The two ends of the search hold an arrangement in common as they were carried "
                  "on, the start end " + std::to_string(fwd_.depth) + " moves deep and the goal "
                  "end " + std::to_string(bwd_.depth) + ": they have met, and " +
                      carriedMovesText() + " (" + visitedText() + "). " + meetingPathText());
          return SlideOutcome::Met;
        }
      }
      Side& side = (bidirectional_ && bwd_.cur->size() < fwd_.cur->size()) ? bwd_ : fwd_;
      Side& other = (&side == &fwd_) ? bwd_ : fwd_;
      // the first level of an end carried on as the relaxed puzzle's: what
      // every arrangement of it is looked up in, and what is found there
      const bool first = atCut(side);
      WallLook look;
      SlideWallRepeats found;
      if (first) {
        look = wallLook(side);
        found.goalEnd = &side == &bwd_;
        found.cut = side.carriedFrom;
        found.guard = look.guard;
        for (const unsigned int level : look.levels) {
          found.levels.push_back(SlideWallLevel{.level = level});
        }
      }
      // The passes the level is made in, as asked or as the disk has room
      // (partsFor), and what the merge into the visited sets beside it may
      // take (visitedMergeBytes): both of the levels still waiting to go in.
      const std::uint64_t merging = visitedMergeBytes();
      // A level a pause cut short, taken up (resume): its passes as they
      // were cut, the disk not asked again, from the pass it was halted in
      // (step). The state names the level it expands, so it is this end's;
      // of a first level after a carry no pass done is ever kept (step),
      // only what its first pass had expanded.
      if (levelKept_ && (levelKept_->goalEnd != (&side == &bwd_) ||
                         levelKept_->depth != side.depth ||
                         (first && levelKept_->nextPass != 0))) {
        tellLog(LogLevel::Warning, "What a pause kept of a level is not of the level the search "
                                   "makes next: that level is made from its first pass.");
        dropKept();
      }
      const bool goesOn = levelKept_.has_value();
      const unsigned int parts = goesOn ? levelKept_->passes : partsFor(side);
      tellParts(side, parts);
      // the levels that left the two newest, either end's, into its
      // visited sets while this level is expanded; of a search taken up,
      // beside its first move, the levels its saved state left waiting
      // (restoreVisited), and how long that took, for the log
      std::function<VisitedEnd()> extra;
      const bool waited = std::exchange(takenUpWaits_, false);
      std::atomic<std::int64_t> waitedMs{-1};
      if (fwd_.pending || bwd_.pending) {
        SetPtr<Key> ours;
        SetPtr<Key> theirs;
        ours.swap(fwd_.pending);
        theirs.swap(bwd_.pending);
        if (search_.phase != nullptr) {
          search_.phase->visitedDone.store(0, std::memory_order_relaxed);
          search_.phase->visitedTotal.store(
              (ours ? visitedWork(*ours, fwd_.visited) : 0) +
                  (theirs ? visitedWork(*theirs, bwd_.visited) : 0),
              std::memory_order_relaxed);
        }
        // stopped in the first, the second does not go in either: both
        // are levels kept (every level is, with nested slides), which
        // restoreVisited looks for when the search is carried on
        extra = [this, ours, theirs, waited, &waitedMs]() {
          const std::int64_t from = waited ? slideClockMs() : 0;
          VisitedEnd end = ours ? insertVisited(ours, fwd_.visited) : VisitedEnd::Whole;
          if (end == VisitedEnd::Whole && theirs) {
            end = insertVisited(theirs, bwd_.visited);
          }
          if (waited && end == VisitedEnd::Whole) {
            waitedMs.store(std::max<std::int64_t>(slideClockMs() - from, 0),
                           std::memory_order_relaxed);
          }
          return end;
        };
      }
      SetPtr<Key> next;
      std::optional<Key> met;
      std::uint64_t oneWayReached = 0;
      std::uint64_t oneWayNew = 0;
      std::uint64_t edgeRepeats = 0;
      // a level cut short is expanded again when the search is carried on
      // (but for the passes a pause in a later one keeps: their count goes
      // with them, and comes back with them)
      const std::uint64_t visitedBefore = visited_.load();
      if (goesOn) {
        visited_.fetch_add(levelKept_->counted);
        if (search_.progress != nullptr) {
          search_.progress->fetch_add(levelKept_->counted, std::memory_order_relaxed);
        }
      }
      const auto levelBegan = std::chrono::steady_clock::now();
      // what the files take before the level, and at their most from here
      (void)store_.takePeakDisk();
      const std::uint64_t diskBefore = store_.used().second;
      unsigned int madeIn = 1;
      // the move under way, told as it is made (step and expand tell its
      // passes through move_; the trace's steps are no moves, and tell none)
      if (search_.moveTell != nullptr) {
        search_.moveTell->begin(&side == &bwd_ ? 1 : 0, side.cur->size(),
                                static_cast<bool>(extra));
      }
      move_ = search_.moveTell;
      armGrabStop(side, depthNow());
      const StepEnd end =
          step(side, bidirectional_ ? other.cur : nullptr, !bidirectional_, true, extra, parts,
               next, met, oneWayReached, oneWayNew, edgeRepeats, &madeIn,
               first ? &look : nullptr, first ? &found : nullptr);
      move_ = nullptr;
      if (grabFired_.exchange(false)) {
        search_.grabStopped = armedBlocks_;
        search_.stopAtGrab.on = false;
      }
      armedBlocks_ = kNoGrabLimit;
      if (search_.partsTell != nullptr) {
        search_.partsTell->end();
      }
      // what taking the saved search up left to this move is in: told with
      // its time, which the line of the taking up could not have (start)
      if (const std::int64_t ms = waitedMs.load(std::memory_order_relaxed); ms >= 0) {
        tellLog(LogLevel::Info,
                "What waited to go into the visited sets of the saved search went in beside "
                "move " + std::to_string(depthNow() + 1) + ", in " +
                    secondsText(std::chrono::milliseconds(ms)) + ".");
      }
      // (a move that did not come whole is under way no longer; one that
      // reached the goal goes on with the pass for it)
      if (search_.moveTell != nullptr && end != StepEnd::Next) {
        if (end == StepEnd::Hit) {
          search_.moveTell->goal();
        } else {
          search_.moveTell->none();
        }
      }
      // (the levels looked in are held here no longer: those that go now,
      // the wall's and the one that leaves the window, free their room)
      look.every.clear();
      look.oneWay.clear();
      if (end == StepEnd::Failed) {
        uncount(visitedBefore);
        // (what a pause kept of the move went with it: step)
        if (goesOn) {
          tellKeptGone();
        }
        return failed();
      }
      if (end == StepEnd::Guard) {
        uncount(visitedBefore);
        search_.wallRepeats.push_back(found);
        return guardRefused(look, found);
      }
      if (end == StepEnd::Stopped) {
        if (levelKept_) {
          // (the first pass counts the arrangements it expands: those kept
          // of it, where it is the pass halted, which are all it expanded
          // but where the last of them could not be kept)
          levelKept_->counted = levelKept_->nextPass == 0 && levelKept_->blocks
                                    ? levelKept_->blocks->keys
                                    : visited_.load() - visitedBefore;
        }
        uncount(visitedBefore);
        search_.levelCut = true;
        return SlideOutcome::Stopped;
      }
      if (end == StepEnd::Hit) {
        const GoalEnd goal = goalFound(chain);
        if (search_.moveTell != nullptr) {
          search_.moveTell->none();
        }
        switch (goal) {
          case GoalEnd::Found:
            return SlideOutcome::Found;
          case GoalEnd::Stopped:
            // as a stop while it was expanded: the level is expanded again
            // (from its start: what a pause kept of it went as the goal was
            // reached, which an abort need not be told)
            uncount(visitedBefore);
            search_.levelCut = true;
            if (goesOn && !aborted()) {
              tellKeptGone();
            }
            return SlideOutcome::Stopped;
          case GoalEnd::Failed:
            break;
        }
        // the path could not be read back: the level was not searched whole
        uncount(visitedBefore);
        if (goesOn) {
          tellKeptGone();
        }
        return failed();
      }
      search_.oneWayRepeats += oneWayReached - oneWayNew;
      search_.windowEdgeRepeats += edgeRepeats;
      tellEdge();
      // A repeat at the window's edge (a window of 4 or more): older ones
      // may go unseen, so a start with no solution might never end. Said
      // once a run, as the count first goes above 0 in it (the debug line
      // of every level has the level's count, and the solve's note the
      // whole search's).
      if (edgeRepeats > 0 && window_ >= kSlideEdgeWindow && !edgeTold_) {
        edgeTold_ = true;
        tellLog(LogLevel::Warning,
                std::to_string(edgeRepeats) + " one-way " +
                    (edgeRepeats == 1 ? "repeat" : "repeats") + " of the " +
                    (&side == &fwd_ ? "start" : "goal") + " end's level " +
                    std::to_string(side.depth + 1) + " reached the edge of the window of " +
                    std::to_string(window_) +
                    " levels (its oldest level): the moves found are right, but older repeats "
                    "may go unseen, so a start with no solution might not end.");
      }
      search_.levelParts = std::max(search_.levelParts, madeIn);
      // prev <- cur <- next; the old prev leaves the newest two (and is
      // held here no longer: with a window of levels it may go at once)
      bool namedLeft = false;
      {
        const SetPtr<Key> old = std::move(side.prev);
        side.prev = side.cur;
        side.cur = next;
        side.depth++;
        if (side.depth >= 2) {
          namedLeft = ageOut(side, old, side.depth - 2);
        }
      }
      // The first level of an end carried on is whole: its wall has done
      // its work. The levels go as a level that leaves the window does:
      // their files at once, or, where the last save names them (pin), once
      // the search is saved again below, so that the state on the disk
      // never names a file that is gone.
      std::vector<std::pair<unsigned int, SetPtr<Key>>> wallGone;
      if (first) {
        wallGone.swap(side.wall);
        for (const auto& [level, set] : wallGone) {
          namedLeft = namedLeft || std::ranges::find(pinned_, set) != pinned_.end();
        }
        search_.wallRepeats.push_back(found);
        tellLog(LogLevel::Info, wallText(found));
      }
      // the level is whole: its split of its time is its end's from here on
      if (search_.moveTell != nullptr) {
        search_.moveTell->whole();
      }
      if (search_.depthProgress != nullptr) {
        search_.depthProgress->store(depthNow(), std::memory_order_relaxed);
      }
      if (search_.onDepth) {
        search_.onDepth(depthNow());
      }
      if (next->size() == 0) {
        // Everything this end can reach is searched without finding the
        // goal, or meeting the other end.
        return SlideOutcome::NoPath;
      }
      if (met && window_ != 0) {
        // no levels to trace a path back through: where the ends met
        metAt_ = s_.decode(*met);
        search_.meeting = meetingAt(metAt_);
        // (the relaxed puzzle's moves are a lower bound of the board's; of
        // a search carried on, the moves at the meeting are)
        tellLog(LogLevel::Info,
                "The two ends of the search met: the start end " + std::to_string(fwd_.depth) +
                    " moves deep, the goal end " + std::to_string(bwd_.depth) +
                    (carried()    ? ", and " + carriedMovesText() + " ("
                     : s_.relaxed ? ", so the relaxed puzzle's goal is " +
                                        std::to_string(depthNow()) +
                                        " moves from its start, and the board's no fewer ("
                                  : ", so the goal is " + std::to_string(depthNow()) +
                                        " moves from the start (") +
                    visitedText() + "). " + meetingPathText());
        return SlideOutcome::Met;
      }
      if (met) {
        if (meetingFound(*met, chain)) {
          return SlideOutcome::Found;
        }
        // an abort while the path was traced is the stop it is
        return aborted() ? SlideOutcome::Stopped : failed();
      }

      // The disk. Making a level takes far more than the level: its runs,
      // with everything the moves reach many times over, and the stages of
      // their merge. What this level took at its most, besides what the
      // search held before it, for each byte it came to, says what the
      // next will take (noteWork): that much must be free, in the budget
      // and on the disk, before the next is begun. When it is not, or the
      // levels kept for tracing back take half the budget, every other one
      // of those goes (not with nested slides, which need them all); then
      // what the search takes in all must fit the budget.
      //
      // With a window of levels the search holds the window, and the level
      // being made with its runs: a level that left the window goes at
      // once. One the last save names stays until the next save (pin), so
      // the search is saved again here, as when levels are thinned: the
      // disk never holds more of the old levels than the one that has just
      // left. (Only a search that saves itself as it runs has such files.)
      if (namedLeft) {
        const auto saveBegan = SaveCadence::Clock::now();
        if (!saveState(nullptr, true)) {
          return saveFailed();
        }
        saves.saved(saveBegan);
        (void)takeSaveSoon();
      }
      // (no state names the wall now: its files go)
      wallGone.clear();
      // The old levels' copies done take their places, and the levels now
      // old enough go to the offload folder (decision 0050), while the
      // next level is made.
      if (!offloadPlace_.empty()) {
        (void)offloadCommit();
        offloadQueue();
        if (search_.offload.pace == OffloadPace::EachLevel) {
          offloadDrain();
        }
      }
      // (a search carried on with levels there may have none of its own)
      offloadSweep();
      std::pair<std::uint64_t, std::uint64_t> used = store_.used();
      const std::uint64_t peak = store_.takePeakDisk();
      search_.diskBytes = std::max(search_.diskBytes, peak);
      if (!folder_.dir.empty()) {
        setDiskBudget();
      }
      const std::uint64_t work = peak > diskBefore ? peak - diskBefore : 0;
      // (not of a level taken up after its first passes: what this run
      // made of it is no level's work)
      if (!next->inMemory() && !goesOn) {
        noteWork(next->bytes(), work, madeIn, merging);
      }
      // What the level to come may take: made in the parts asked for; left
      // to the disk (parts 0), made at once for the thinning, which gives
      // room back before more passes are spent on it, and after that in the
      // fewest parts that fit (the most, when none does: the search then
      // stops for the disk below).
      unsigned int nextParts = search_.parts != 0 ? partsFor(side) : 1;
      std::uint64_t need = nextLevelNeed(side, *next, nextParts);
      unsigned int thinned = 0;
      if (diskChosen_ && !s_.nested && window_ == 0) {
        const std::uint64_t level = next->bytes();
        const std::uint64_t storedBefore = storedDiskBytes();
        const std::optional<std::uint64_t> freeBefore = freeDisk();
        const auto tight = [&]() {
          const std::uint64_t stored = storedDiskBytes();
          if (stored > disk_.bytes / 2 || stored + need > disk_.bytes) {
            return true;
          }
          // the disk itself, with what the thinning so far gives back
          return freeBefore && *freeBefore + (storedBefore - stored) <
                                   reserve() + used.first + need;
        };
        while (interval_ < (1U << 30) && storedDiskBytes() > level && tight()) {
          thin();
          thinned++;
        }
        if (thinned > 0) {
          releaseFreeMemory();
          // The levels thinned out are files the last save names, which
          // stay until the next (pin): saved again now, so that the room
          // they take is there for the level to come.
          if (!pinned_.empty()) {
            if (!saveState(nullptr, true)) {
              return saveFailed();
            }
            (void)takeSaveSoon();
          }
          used = store_.used();
        }
      }
      if (search_.parts == 0) {
        nextParts = partsFor(side);
        need = nextLevelNeed(side, *next, nextParts);
      }
      // A window search whose disk has no room for the next level made at
      // once moves the window's older levels to the offload folder, when
      // asked to (SlideOffload::whenFull; decision 0054): what the room
      // lacks, waited for, and what the level after will lack (its need
      // and the level it adds, grown as this one grew), begun now so that
      // it is moved while the next level is made. Moved before more parts:
      // a pass costs a whole expansion, a move mostly the network beside
      // the work. The parts the disk needs then, as ever.
      if (window_ != 0 && offloadOn_ && diskChosen_) {
        const std::uint64_t whole =
            nextLevelNeed(side, *next, search_.parts != 0 ? std::min(search_.parts, kSlideMaxParts) : 1);
        // a move's growth: an end's levels are two moves apart
        double growth = 1;
        if (side.prev && side.prev->size() != 0) {
          growth = std::sqrt(std::clamp(
              static_cast<double>(next->size()) / static_cast<double>(side.prev->size()), 1.0, 4.0));
        }
        const auto ahead = static_cast<std::uint64_t>(
            (static_cast<double>(whole) + static_cast<double>(next->bytes())) * growth);
        queueWindow(roomLacking(ahead), true);
        bool saveBroke = false;
        if (!offloadWait([&]() { return roomLacking(whole) > 0; },
                         [&]() { queueWindow(roomLacking(whole)); }, saves, saveBroke)) {
          return saveBroke ? saveFailed() : SlideOutcome::Stopped;
        }
        offloadSweep();
        used = store_.used();
        if (search_.parts == 0) {
          nextParts = partsFor(side);
          need = nextLevelNeed(side, *next, nextParts);
        }
      }
      // Short of room on its disk, the search waits for the copies to the
      // offload folder before it gives up on the disk below (decision 0050).
      if (window_ == 0 && !offloadPlace_.empty() && diskChosen_) {
        bool saveBroke = false;
        const auto isShort = [&]() {
          const std::pair<std::uint64_t, std::uint64_t> now = store_.used();
          if (now.second > disk_.bytes) {
            return true;
          }
          const std::optional<std::uint64_t> free = freeDisk();
          return free && *free < reserve() + now.first + need;
        };
        if (!offloadWait(isShort, [this]() { offloadQueue(); }, saves, saveBroke)) {
          return saveBroke ? saveFailed() : SlideOutcome::Stopped;
        }
        used = store_.used();
      }
      const std::optional<std::uint64_t> freeNow =
          folder_.dir.empty() ? std::nullopt : freeDisk();
      {
        const Side& otherEnd = &side == &fwd_ ? bwd_ : fwd_;
        std::size_t kept = 0;
        std::size_t visitedSets = 0;
        for (const Side* s : {&fwd_, &bwd_}) {
          kept += s->stored.size();
          visitedSets += s->visited.size();
        }
        char line[512];
        std::snprintf(
            line, sizeof(line),
            "The %s end is %u moves deep (the %s end %u, %llu in all): the level has %zu "
            "arrangements, %llu visited in all; one-way %llu reached, %llu new; ",
            &side == &fwd_ ? "start" : "goal", side.depth, &side == &fwd_ ? "goal" : "start",
            otherEnd.depth, static_cast<unsigned long long>(depthNow()), next->size(),
            static_cast<unsigned long long>(visited_.load()),
            static_cast<unsigned long long>(oneWayReached),
            static_cast<unsigned long long>(oneWayNew));
        char keeps[256];
        if (window_ > kSlideMinWindow + 1) {
          // the oldest of several levels looked in: the window's edge
          std::snprintf(keeps, sizeof(keeps),
                        "a window of %u levels (%zu before the newest two, both ends), %llu "
                        "one-way repeats at its edge (its oldest level: 0 while the window "
                        "holds every repeat); ",
                        window_, kept, static_cast<unsigned long long>(edgeRepeats));
        } else if (window_ != 0) {
          // one level looked in, or none: no count that tells of the window
          std::snprintf(keeps, sizeof(keeps),
                        "a window of %u levels (%zu before the newest two, both ends; no count "
                        "at its edge, which a window of 4 or more has); ",
                        window_, kept);
        } else {
          std::snprintf(keeps, sizeof(keeps), "%zu levels kept (every %u), %zu visited sets; ",
                        kept, interval_, visitedSets);
        }
        char ratio[64];
        std::snprintf(ratio, sizeof(ratio), "%.1f", workRatio_);
        tellLog(LogLevel::Debug,
                std::string(line) + keeps + "disk " + bytesText(used.second) +
                    (diskChosen_ ? " of " + bytesText(disk_.bytes) : std::string()) + ", free " +
                    (freeNow ? bytesText(*freeNow) : std::string("unknown")) + ", memory " +
                    bytesText(used.first) + "; the level is " + bytesText(next->bytes()) +
                    (next->inMemory() ? " in memory" : " on the disk") + ", and making it took " +
                    bytesText(work) + " of the disk at its most" +
                    (madeIn > 1 ? ", in " + std::to_string(madeIn) + " parts" : std::string()) +
                    "; the next may take " + bytesText(need) +
                    (nextParts > 1 ? " in " + std::to_string(nextParts) + " parts" : std::string()) +
                    " (" +
                    (workMeasured_
                         ? std::string(ratio) +
                               (nextParts > 1 ? " times a level's bytes when it is made at once, "
                                                "at the most of the last levels, of which each "
                                                "part takes the level and its share of the "
                                                "rest, and a margin"
                                              : " times a level's bytes at the most of the last "
                                                "levels, and a margin")
                         : "nothing measured yet") +
                    "); the level took " +
                    secondsText(std::chrono::steady_clock::now() - levelBegan) + "." +
                    (offloadPlace_.empty()
                         ? std::string()
                         : " Offload folder: " + bytesText(store_.offloadUsed()) + " of levels, " +
                               std::to_string(mover_ ? mover_->pending() : 0) +
                               " being moved, " + std::to_string(search_.offloadedFiles) +
                               " moved in this run, " +
                               secondsText(std::chrono::milliseconds(search_.offloadWaitMs)) +
                               " waited for them."));
      }
      if (thinned > 0) {
        tellLog(LogLevel::Debug,
                "The levels kept for tracing back were thinned out " + std::to_string(thinned) +
                    (thinned == 1 ? " time" : " times") +
                    " to leave room on the disk for the next level: every " +
                    std::to_string(interval_) + "th level is kept now, " +
                    bytesText(storedDiskBytes()) + " of them.");
      }
      if (diskChosen_ && used.second > disk_.bytes) {
        tellLog(LogLevel::Debug, "The search takes " + bytesText(used.second) +
                                     " on the disk, more than the " + bytesText(disk_.bytes) +
                                     " it may (" +
                                     (window_ != 0 ? "the window's older levels "
                                                   : "the levels kept for tracing back ") +
                                     bytesText(storedDiskBytes()) + ", the newest level " +
                                     bytesText(next->bytes()) + ").");
        char gb[32];
        std::snprintf(gb, sizeof(gb), "%.1f GB", static_cast<double>(disk_.bytes) / 1e9);
        const std::string reason = diskBudgetReason(disk_);
        search_.diskHeldToFree = disk_.heldToFree;
        noteDiskStop(side, *next, need, nextParts, true, used, std::nullopt);
        search_.error = "The search filled the disk space it may use (" + std::string(gb) +
                        " in " + folder_.dir.parent_path().string() +
                        (reason.empty() ? "" : ", " + reason) + "): its next move needs about " +
                        bytesText(search_.diskStop->needBytes) + " more.";
        return SlideOutcome::Disk;
      }
      // The disk itself: other programs take from it too, so the search
      // stops while there is still room to save itself (its sets in memory
      // written out) and to make the next level.
      if (diskChosen_) {
        const std::optional<std::uint64_t> free = freeDisk();
        const std::uint64_t want = reserve() + used.first + need;
        if (free && *free < want) {
          tellLog(LogLevel::Debug,
                  "The disk has " + bytesText(*free) + " free, less than the " + bytesText(want) +
                      " the search needs to save itself and make the next level (a reserve of " +
                      bytesText(reserve()) + ", " + bytesText(used.first) +
                      " in memory, and " + bytesText(need) + " for the level to come, whose "
                      "runs and merges take several times what the level comes to" +
                      (nextParts > 1 ? ", made in " + std::to_string(nextParts) + " parts"
                                     : std::string()) +
                      ").");
          search_.diskHeldToFree = true;
          noteDiskStop(side, *next, need, nextParts, false, used, free);
          search_.error = "The disk is nearly full: the search's next move needs about " +
                          bytesText(want) + " in " + folder_.dir.parent_path().string() +
                          ", and the disk has " + bytesText(*free) +
                          " free. The search stopped while it could still save itself.";
          return SlideOutcome::Disk;
        }
      }
      if (!evict()) {
        return failed();
      }

      // From the goal too, once a level is wide and the goal is one
      // arrangement: the goal cannot be any nearer than the levels so far.
      // With nested slides only where the moves can be made backwards.
      if (!bidirectional_ && goal_ && !search_.oneEnd && (!s_.nested || s_.backMoves) &&
          fwd_.cur->size() >= meetFrom) {
        bwd_.cur = single(*goal_);
        if (!bwd_.cur) {
          return failed();
        }
        if (window_ == 0) {
          bwd_.stored.emplace_back(0, bwd_.cur);
        }
        bidirectional_ = true;
        tellLog(LogLevel::Debug, "The search goes on from the goal too: the start end's level " +
                                     std::to_string(fwd_.depth) + " has " +
                                     std::to_string(fwd_.cur->size()) + " arrangements.");
      }

      if (search_.onLevel) {
        char line[320];
        std::snprintf(
            line, sizeof(line),
            "%s level %u: %zu arrangements, one-way %llu, %llu new, %zu sets, interval %u, "
            "disk %.1f MB, memory %.1f MB, %.1f s, made in %.1f MB",
            &side == &fwd_ ? "start" : "goal", side.depth, next->size(),
            static_cast<unsigned long long>(oneWayReached),
            static_cast<unsigned long long>(oneWayNew), side.visited.size(), interval_,
            static_cast<double>(used.second) / 1e6, static_cast<double>(used.first) / 1e6,
            std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count(),
            static_cast<double>(work) / 1e6);
        // (a window of levels: its size and the one-way repeats found in
        // its oldest level, which with a window of 3 is every repeat found,
        // and with 4 or more the count at the window's edge, 0 while the
        // window is wide enough; every other search's line is as it always
        // was)
        std::string traced = line;
        if (window_ != 0) {
          traced += ", window " + std::to_string(window_) + ", oldest " +
                    std::to_string(edgeRepeats);
        }
        // (and the passes of a level made in parts)
        if (madeIn > 1) {
          traced += ", parts " + std::to_string(madeIn);
        }
        search_.onLevel(traced);
      }
      releaseFreeMemory();

      // A save point asked for: here, with a level just done and none
      // begun, the search stops and is saved (run) without redoing
      // anything when it is carried on. Only after a level of this run, so
      // that a run always gets further than it began. Whoever may ask for
      // it is told first (onLevelEnd): a stop wished for the end of the
      // level under way is asked for only now, having been free to be taken
      // back until here.
      if (folder_.hasBase()) {
        if (search_.onLevelEnd) {
          search_.onLevelEnd();
        }
        if (search_.savePoint.stopRequested()) {
          return SlideOutcome::Stopped;
        }
      }
      // (the search goes on: what is told from here is the next move)
      if (search_.moveTell != nullptr) {
        search_.moveTell->pastEnd();
      }
      if (atMaxDepth()) {
        return SlideOutcome::Stopped;
      }

      // An autosave, so a crash loses no more than this; or the save a
      // puzzle file saved meanwhile asked for (SlideSearch::saveSoon),
      // which does not wait for the autosave's time.
      if (search_.autosave && folder_.hasBase()) {
        const bool asked = takeSaveSoon();
        if (search_.autosaveEveryLevel || asked || saves.due()) {
          const auto saveBegan = SaveCadence::Clock::now();
          if (!saveState(nullptr, true)) {
            return saveFailed();
          }
          saves.saved(saveBegan);
        }
      }
    }
  }

  // The level `level` of a side, when the search still has it.
  SetPtr<Key> levelAt(const Side& side, unsigned int level) const {
    if (level == side.depth) {
      return side.cur;
    }
    if (level + 1 == side.depth) {
      return side.prev;
    }
    for (const auto& [l, set] : side.stored) {
      if (l == level) {
        return set;
      }
    }
    return nullptr;
  }

  // k with one loose piece at each stop of its class, and with one piece
  // that stands at a stop of a class loose in it: added to out.
  void looseVariants(Key k, std::vector<Key>& out) const {
    for (unsigned int i = 0; i < s_.n; i++) {
      const PosTable& t = s_.t[i];
      if (t.members.empty()) {
        continue;
      }
      const std::size_t p = idx(s_.posOf(k, i));
      if (p >= t.real) {
        for (const int stop : t.members[p - t.real]) {
          out.push_back(s_.canon(s_.with(k, i, stop)));
        }
      } else if (t.cls[p] >= 0) {
        out.push_back(s_.canon(s_.with(k, i, asInt(t.real) + t.cls[p])));
      }
    }
  }

  // An arrangement of `before` one move from x, the first in the order the
  // moves are tried, by moving backwards from x; failing that (x reached
  // only by moves that cannot be made backwards) the first arrangement of
  // `before` that reaches x. With towardGoal, `before` is a level of the
  // goal end of a search with nested slides, a move nearer the goal: the
  // arrangement is one that x's own moves lead to, one-way or not.
  bool stepBack(Key x, const SetPtr<Key>& before, Key& y, bool towardGoal) {
    // a level in the offload folder that cannot be read says so (decision 0050)
    const auto readFailed = [&]() {
      if (store_.away(*before)) {
        store_.offloadReadFailed(*before);
      } else {
        store_.ioFailed();
      }
    };
    if (!before->reload()) {
      readFailed();
      return false;
    }
    SlideMover<Key>& mover = movers_[0]->value;
    std::vector<Key> cand;
    mover.moves(x, [&](Key raw, bool oneWay) {
      if (!oneWay || s_.loose || towardGoal) {
        cand.push_back(s_.canon(raw));
      }
      return false;
    });
    if (s_.loose) {
      // A move told one way does not come back as it went: the arrangement
      // before may differ from what x's own moves give by a piece that is
      // loose in the one and in place in the other. Those are tried too,
      // and each one found is checked by its moves.
      const std::size_t told = cand.size();
      looseVariants(x, cand);
      for (std::size_t i = 0; i < told; i++) {
        looseVariants(cand[i], cand);
      }
    }
    std::vector<Key> sorted(cand);
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    std::vector<char> found(sorted.size(), 0);
    typename Set::Reader reader(*before, std::size_t{1} << 12);
    if (!reader.ok() || !before->find(sorted.data(), sorted.size(), found.data(), reader)) {
      readFailed();
      return false;
    }
    for (const Key c : cand) {
      const auto at = static_cast<std::size_t>(
          std::lower_bound(sorted.begin(), sorted.end(), c) - sorted.begin());
      if (found[at] == 0) {
        continue;
      }
      if (s_.loose && !mover.moves(c, [&](Key raw, bool) { return s_.canon(raw) == x; })) {
        found[at] = 0;
        continue;
      }
      y = c;
      return true;
    }
    // a level of the goal end is made of the arrangements that move into
    // the one before it
    SL_ASSERT(!towardGoal);
    // Try every arrangement of the level before, keeping the first.
    std::mutex bestMutex;
    std::optional<Key> best;
    std::atomic<bool> blockFailed{false};
    std::atomic<bool> gaveUp{false};
    std::atomic<std::size_t> nextBlock{0};
    const std::size_t blocks = before->blocks();
    pool_->run(threads_, [&](unsigned int th) {
      SlideMover<Key>& m = movers_[th]->value;
      typename Set::Reader r(*before);
      std::vector<Key> keys;
      for (;;) {
        const std::size_t b = nextBlock.fetch_add(1);
        if (b >= blocks || blockFailed.load()) {
          break;
        }
        // an abort: a block left out may hold the first, so none is given
        if (aborted()) {
          gaveUp.store(true);
          break;
        }
        {
          const std::lock_guard<std::mutex> lock(bestMutex);
          if (best && before->firstKey(b) > *best) {
            break;
          }
        }
        if (!r.block(b, keys)) {
          blockFailed.store(true);
          break;
        }
        for (const Key k : keys) {
          if (m.moves(k, [&](Key raw, bool) { return s_.canon(raw) == x; })) {
            const std::lock_guard<std::mutex> lock(bestMutex);
            if (!best || k < *best) {
              best = k;
            }
            break;
          }
        }
      }
    });
    if (blockFailed.load()) {
      readFailed();
      return false;
    }
    if (gaveUp.load()) {
      return false;
    }
    // there always is one; without it there is no path to give
    SL_ASSERT(best.has_value());
    y = *best;
    return true;
  }

  // The path from x, `level` moves from this end, back to the end: each
  // arrangement of the level before, through the levels kept, searching
  // out from x across the gaps where levels were thinned. False when it
  // could not be read back, and when an abort ended it (aborted(): the
  // search across a gap is as long as the levels it crosses were; a pause
  // waits for the path).
  bool traceSide(Side& side, Key x, unsigned int level, std::vector<Key>& chain) {
    const bool towardGoal = &side == &bwd_ && s_.nested;
    // the levels moved to the offload folder are read there, one after the
    // other, maybe over a slow network (decision 0050)
    std::uint64_t awayBytes = 0;
    std::size_t away = 0;
    for (const auto& [l, set] : side.stored) {
      if (store_.away(*set)) {
        away++;
        awayBytes += set->bytes();
      }
    }
    if (away > 0) {
      tellLog(LogLevel::Info,
              "The path is traced back through " + std::to_string(away) + " levels of the " +
                  (&side == &fwd_ ? "start" : "goal") + " end in the offload folder (" +
                  bytesText(awayBytes) + "): each is read there, its index and a few of its "
                  "blocks, which over a network takes a while.");
    }
    while (level > 0) {
      if (const SetPtr<Key> before = levelAt(side, level - 1)) {
        Key y = 0;
        if (!stepBack(x, before, y, towardGoal)) {
          return false;
        }
        chain.push_back(y);
        x = y;
        level--;
        continue;
      }
      // The nearest level kept below: a search out from x as many moves
      // as the gap is wide finds, at its last level, an arrangement of
      // that level; then back through the search's levels to x.
      unsigned int c = 0;
      for (const auto& [l, set] : side.stored) {
        if (l < level - 1 && l > c) {
          c = l;
        }
      }
      const SetPtr<Key> target = levelAt(side, c);
      SL_ASSERT(target != nullptr);
      const unsigned int r = level - c;
      // a search of its own, as long as the levels it crosses were: said
      // in a debug log (and where the tests stop a trace)
      tellLog(LogLevel::Debug,
              "The path is traced across " + std::to_string(r) +
                  " moves whose levels were thinned out (from level " + std::to_string(level) +
                  " back to level " + std::to_string(c) +
                  "): they are searched again, out from the arrangement found.");
      Side ball;
      ball.cur = single(x);
      if (!ball.cur) {
        return false;
      }
      std::vector<SetPtr<Key>> ballLevels{ball.cur};
      std::optional<Key> met;
      for (unsigned int i = 1; i <= r; i++) {
        SetPtr<Key> next;
        std::uint64_t reached = 0;
        std::uint64_t fresh = 0;
        std::uint64_t edge = 0;
        const StepEnd end = step(ball, i == r ? target : nullptr, false, false, {}, 1, next, met,
                                 reached, fresh, edge);
        if (end != StepEnd::Next) {
          return false;
        }
        ball.prev = ball.cur;
        ball.cur = next;
        ball.depth++;
        ballLevels.push_back(next);
        if (search_.traced != nullptr) {
          search_.traced->fetch_add(1, std::memory_order_relaxed);
        }
      }
      SL_ASSERT(met.has_value());
      // from the meeting arrangement back through the search to x
      std::vector<Key> back;
      Key z = *met;
      for (unsigned int i = r - 1; i >= 1; i--) {
        Key y = 0;
        if (!stepBack(z, ballLevels[i], y, false)) {
          return false;
        }
        back.push_back(y);
        z = y;
      }
      chain.insert(chain.end(), back.rbegin(), back.rend());
      chain.push_back(*met);
      x = *met;
      level = c;
    }
    return true;
  }

  // How goalFound ended.
  enum class GoalEnd : std::uint8_t { Found, Stopped, Failed };

  // The goal is one move from the level being expanded: the first
  // arrangement of that level it is one move from (so that every run finds
  // the same path), then the path back from there. The threads stopped at
  // the first hit any of them made, so the level is gone through again, on
  // every thread: they take its blocks in order, the lowest arrangement
  // with a move to the goal is kept, and a thread ends at a block that
  // begins above it (as stepBack looks for an arrangement before). Told as
  // a part of the move (SlidePhase::Goal), and a stop is heard at each
  // block: the level is then expanded again when the search carries on.
  GoalEnd goalFound(std::vector<Key>& chain) {
    if (!fwd_.cur->reload()) {
      store_.ioFailed();
      return GoalEnd::Failed;
    }
    Set& level = *fwd_.cur;
    if (search_.phase != nullptr) {
      search_.phase->begin(SlidePhase::Goal, level.size());
    }
    std::mutex bestMutex;
    std::optional<Key> best;
    std::atomic<bool> readFailed{false};
    std::atomic<bool> halt{false};
    std::atomic<std::size_t> nextBlock{0};
    const std::size_t blocks = level.blocks();
    pool_->run(threads_, [&](unsigned int th) {
      SlideMover<Key>& m = movers_[th]->value;
      typename Set::Reader r(level);
      std::vector<Key> keys;
      for (;;) {
        const std::size_t b = nextBlock.fetch_add(1);
        if (b >= blocks || readFailed.load() || halt.load()) {
          break;
        }
        {
          const std::lock_guard<std::mutex> lock(bestMutex);
          if (best && level.firstKey(b) > *best) {
            break;
          }
        }
        if (!r.block(b, keys)) {
          readFailed.store(true);
          break;
        }
        std::uint64_t n = 0;
        for (const Key k : keys) {
          n++;
          if (m.moves(k, [&](Key raw, bool) { return s_.isGoal(s_.canon(raw)); })) {
            const std::lock_guard<std::mutex> lock(bestMutex);
            if (!best || k < *best) {
              best = k;
            }
            break;
          }
        }
        if (search_.phase != nullptr) {
          search_.phase->done.fetch_add(n, std::memory_order_relaxed);
        }
        if (search_.stop.stopRequested()) {
          halt.store(true);
        }
      }
    });
    if (search_.phase != nullptr) {
      search_.phase->end();
    }
    if (readFailed.load()) {
      store_.ioFailed();
      return GoalEnd::Failed;
    }
    // a block left out by a stop may hold a lower arrangement than the one
    // kept: no path is given from a level not gone through
    if (halt.load()) {
      return GoalEnd::Stopped;
    }
    // some thread found one while the level was expanded
    SL_ASSERT(best.has_value());
    const Key from = *best;
    // the goal it moves to: the first, in the order its moves are tried
    Key goalKey = 0;
    const bool reaches = movers_[0]->value.moves(from, [&](Key raw, bool) {
      const Key canon = s_.canon(raw);
      if (!s_.isGoal(canon)) {
        return false;
      }
      goalKey = canon;
      return true;
    });
    SL_ASSERT(reaches);
    chain.push_back(goalKey);
    chain.push_back(from);
    if (!traceSide(fwd_, from, fwd_.depth, chain)) {
      // no path is given: what the trace put in the chain so far is not one
      // (the caller takes a chain that is not empty for the path)
      chain.clear();
      return aborted() ? GoalEnd::Stopped : GoalEnd::Failed;
    }
    std::reverse(chain.begin(), chain.end());
    return GoalEnd::Found;
  }

  // The two ends met at m: the path from the start to m, then on to the
  // goal.
  bool meetingFound(Key m, std::vector<Key>& chain) {
    std::vector<Key> toStart{m};
    if (!traceSide(fwd_, m, fwd_.depth, toStart)) {
      return false;
    }
    std::vector<Key> toGoal{m};
    if (!traceSide(bwd_, m, bwd_.depth, toGoal)) {
      return false;
    }
    chain.assign(toStart.rbegin(), toStart.rend());
    chain.insert(chain.end(), toGoal.begin() + 1, toGoal.end());
    return true;
  }

  const SlideSpace<Key>& s_;
  SlideSearch& search_;
  std::uint64_t problemKey_;
  std::uint64_t searchKey_;
  /// How long resume() took over the visited sets (restoreVisited), for the log.
  std::chrono::steady_clock::duration restoreVisitedTime_{};
  /// A search taken up whose first move is still to come, with a level that
  /// waits to go into the visited sets beside it (restoreVisited; start).
  bool takenUpWaits_ = false;
  SearchFolder folder_;
  SetStore<Key> store_;
  std::unique_ptr<ThreadPool> ownPool_;
  ThreadPool* pool_ = nullptr;
  unsigned int threads_ = 1;
  // The tell of the move under way while the main loop's step makes it
  // (SlideSearch::moveTell); null in any other step.
  SlideMoveTell* move_ = nullptr;
  // One mover per thread, and one more for the thread that merges the
  // visited sets while the others expand.
  std::vector<std::unique_ptr<CacheLineBox<SlideMover<Key>>>> movers_;
  std::optional<Key> goal_;
  Side fwd_;
  Side bwd_;
  bool bidirectional_ = false;
  // The levels each end keeps (SlideSettings::window, where this search has
  // a window: run); 0 for every level.
  unsigned int window_ = 0;
  // A repeat at the window's edge was told in the log in this run (loop).
  bool edgeTold_ = false;
  // The arrangement the two ends met at (SlideOutcome::Met).
  SlideState metAt_;
  // The search ended because the first level of an end carried on as the
  // relaxed puzzle's found an arrangement in its guard level (guardRefused):
  // it is not saved, and its folder goes. And whether the level, made in
  // parts, ended before its last part (what was found is no full count).
  bool guardRefused_ = false;
  bool guardPartial_ = false;
  // What a pause kept of the level it cut short (step): the passes done of
  // a level made in parts, where it came in a later pass, and the blocks
  // done of the pass it halted. From that step to the stop's save (run),
  // which names both in the sidecar beside the state (kPartsFile,
  // SavedParts: saveKept) or drops them; or what was taken up from there
  // (resume, takeUpKept) until the step that goes on with it. Its sets stand
  // among the live sets (forEachLiveSet), so a save writes them to files
  // and numbers its files after theirs.
  std::optional<LevelKept> levelKept_;
  // The sidecar that what is held was taken up from is still beside the
  // state (takeUpKept), every file it names as it was: until the level goes
  // on and its merges take them, or they are dropped (forgetSidecar).
  bool sidecarThere_ = false;
  // What takeUpKept tells of the work it took up, told once the move has
  // the room to go on from it (resume, halfBuiltHasRoom): a run that stops
  // for the disk before the move never says it went on.
  std::vector<std::string> keptTold_;
  // The tests' stop inside a move (SlideSearch::stopAtGrab): the run's
  // stop source it asks for a pause, the pass and the block it stops at in
  // the move under way (armGrabStop), and whether it did (set by the thread
  // whose grab it refused, read once the expansion's threads are joined).
  static constexpr std::size_t kNoGrabLimit = std::numeric_limits<std::size_t>::max();
  std::optional<StopSource> grabStop_;
  unsigned int armedPass_ = 0;
  std::size_t armedBlocks_ = kNoGrabLimit;
  std::atomic<bool> grabFired_{false};
  unsigned int interval_ = 1;
  std::atomic<std::uint64_t> visited_{0};
  // Of a search carried on as the relaxed puzzle's: what the saved search it
  // was made from had visited (SavedSearch::carriedVisited), of visited_.
  std::uint64_t carriedVisited_ = 0;
  // The saved search this one was made from while it is still to delete it
  // (SavedSearch::source; freeSource), read from the state and saved again
  // with it; what was told of a deletion left for another time; and the
  // state the search was taken up from, as it is on the disk
  // (takeUpSource).
  SavedSource source_;
  SourceTries sourceTries_;
  SavedSearch takenUp_;
  // The sets the last save named (see pin), and how far the search was.
  std::vector<SetPtr<Key>> pinned_;
  std::string pinnedDeep_;
  // The most disk the making of a level took, besides what the search held
  // before it, for each byte the level came to: the greatest of the last
  // few levels that went to the disk (kLevelWorkRatio until one has).
  double workRatio_ = kLevelWorkRatio;
  std::array<double, 4> workRatios_{};
  unsigned int workLevels_ = 0;
  bool workMeasured_ = false;
  // Why the saved search could not be carried on (resume), for the log.
  std::string resumeWhy_;
  DiskBudget disk_;
  bool diskChosen_ = false;
  // The space free on the disk freeDisk last found (before the pretended
  // disk), and what the search's files took then (freeDiskSeen).
  std::optional<std::pair<std::uint64_t, std::uint64_t>> freeSeen_;
  // The offload folder (decision 0050): this search's folder there (empty:
  // none); whether levels go there now, the folder was made, and its being
  // full was told; the most the files may take there and the free space
  // they leave.
  std::filesystem::path offloadPlace_;
  bool offloadOn_ = false;
  // offloadPlace_ is held in SlideSearch::folderUse (offloadSetup).
  bool offloadHeld_ = false;
  // folder_'s place, held in SlideSearch::folderUse while this lives (none
  // without a work folder): kept, so that the destructor makes no path.
  std::filesystem::path heldPlace_;
  bool offloadMade_ = false;
  bool offloadFullTold_ = false;
  std::uint64_t offloadCap_ = 0;
  std::uint64_t offloadReserve_ = 0;
  std::optional<std::uint64_t> offloadFreeAtStart_;
  // The copies handed to the mover, by their numbers, and the sets being
  // copied, with their copies' numbers.
  struct OffloadJob {
    std::weak_ptr<Set> set;
    std::filesystem::path to;
    // a window's level, held while it is copied (decision 0054), so that
    // its file stays until the copy is done even when it leaves the window
    // meanwhile (on some systems a file being read cannot be deleted)
    SetPtr<Key> hold;
  };
  std::uint64_t nextJob_ = 1;
  std::map<std::uint64_t, OffloadJob> jobs_;
  std::map<const Set*, std::uint64_t> moving_;
  // The files of levels moved that the last save names: deleted after the
  // next save.
  std::vector<std::filesystem::path> unlinkAfterSave_;
  // The search's folders in offload folders that the saved search carried
  // on named: they go with the search when it is not kept.
  std::vector<std::filesystem::path> offloadSeen_;
  // The reads of files in the offload folder paced as over a network (an
  // A/B switch: SlideOffload::readBytesPerSecond, readLatencyMs); null for
  // none.
  std::unique_ptr<levels::ReadThrottle> throttle_;
  // A window's levels in the offload folder (decision 0054), each held here
  // too, so that one nothing else holds (it left the window, and no save
  // names it) is deleted there by the mover (offloadSweep), not by its set
  // on the search's thread.
  std::vector<SetPtr<Key>> awaySets_;
  // The run's moves are over (offloadFinish): a file there goes at once.
  bool offloadEnded_ = false;
  // Last, so that it stops (and joins its thread) before anything else goes.
  std::unique_ptr<OffloadMover> mover_;
};

// Mixed into the name of a search with loose stops, of one whose keys hold
// codes for the stops only, and of one whose keys keep the copies of a
// piece as one number (tableSearch).
inline constexpr unsigned int kLooseFormat = 0x4c53;
inline constexpr unsigned int kCompactFormat = 0x434b;
inline constexpr unsigned int kPackedFormat = 0x504b;
// Mixed into the name of a search asked for ranked keys, before whether its
// keys are ranked (SlideNaming::ranked).
inline constexpr unsigned int kRankedFormat = 0x524b;
// Mixed into the name of a search asked for the relaxed puzzle, before
// whether it is the relaxed puzzle's (SlideNaming::relaxed).
inline constexpr unsigned int kRelaxedFormat = 0x524c;
// Mixed into the name of a search asked to keep a window of levels, before
// the window (SlideNaming::window).
inline constexpr unsigned int kWindowFormat = 0x574e;
// Mixed into the name of a search that is one half of a search split where
// its two ends met (SlideBoard::part).
inline constexpr unsigned int kPartFormat = 0x4846;

// What tableSearch did: searched; nothing, because the key cannot hold the
// search (or with savedOnly none is saved), which a wider key may; nothing,
// because the search asked for is not one these tables can make in any key.
enum class Tabled { Searched, NoFit, NotThis };

// The tables of a search and what it goes by.
template <class Key>
struct NamedSpace {
  SlideSpace<Key> space;
  std::uint64_t problemKey = 0;
  // Names the search: the folder of a saved one.
  std::uint64_t name = 0;
};

// Which tables a search is made with (SlideSpace::build): the stops of a
// grid cell as one, a code for every position, the copies of a piece as one
// number (eachKey says when); whether only a search that can go from the
// goal as well will do (nested slides: see findSlidePath); ranked keys, and
// the relaxed puzzle, whose keys are ranked (eachKey says when).
struct TableForm {
  bool loose = false;
  bool plainKeys = false;
  bool pack = false;
  bool bothEnds = false;
  bool ranked = false;
  bool relaxed = false;
};

// What a search works on, as nameSpace and its callers pass it about.
struct SlideBoard {
  const Puzzle& puzzle;
  const Problem& problem;
  const Voxel& tray;
  const std::vector<Cell3List>& cells;
  const std::vector<Cell3List>& outlines;
  // What of the options names the search: all that nameSpace sees of them.
  const SlideNaming& naming;
  const SlideState& initial;
  const GoalCheck& goals;
  const StopGrid& stops;
  // One half of a search with a window of levels that was split where its
  // two ends met (findSlidePath): from the start to the arrangement they
  // met at, or from that arrangement to the goal. A search of its own name,
  // which no search of a whole start takes up.
  bool part = false;
};

// The name of the search of `b` over its tables `space` (nameSpace), of
// the problem `problemKey`: the problem, the start and everything the
// search depends on, so a saved search is carried on only by its own.
template <class Key>
std::uint64_t searchKeyOf(const SlideBoard& b, const SlideSpace<Key>& space, std::uint64_t problemKey) {
  const SlideNaming& naming = b.naming;
  Fingerprint f;
  f.u64(problemKey);
  f.u32(static_cast<std::uint32_t>(sizeof(Key)));
  f.flag(naming.nested);
  f.flag(space.partial);
  f.flag(space.vertical);
  // without a grid what the coarse step of 1 mixed, so the searches saved
  // before the grid are carried on
  f.i32(b.stops.size > 1 ? b.stops.size : 1);
  if (b.stops.size > 1) {
    for (const std::vector<std::array<int, 2>>& v : b.stops.offsets) {
      f.u32(static_cast<std::uint32_t>(v.size()));
      for (const std::array<int, 2>& o : v) {
        f.i32(o[0]);
        f.i32(o[1]);
      }
    }
  }
  f.flag(naming.likePiecesApart);
  f.u32(space.n);
  f.key(space.startKey);
  for (unsigned int i = 0; i < space.n; i++) {
    for (const Cell3& c : b.cells[i]) {
      f.i32(c.x);
      f.i32(c.y);
      f.i32(c.z);
    }
    const Place& p = b.initial.places[i];
    f.i32(p.x);
    f.i32(p.y);
    f.i32(p.z);
    f.u8(p.trans);
    for (const char g : space.t[i].atGoal) {
      f.u8(static_cast<std::uint8_t>(g));
    }
  }
  // only with loose stops, and only with codes for the stops alone, so
  // the searches saved without are carried on (findSlidePath)
  if (space.loose) {
    f.u32(kLooseFormat);
  }
  if (space.compact) {
    f.u32(kCompactFormat);
  }
  if (space.packed) {
    f.u32(kPackedFormat);
  }
  // ranked keys asked for: a search of its own whether or not the board has
  // them (as the window, below), so a search without them never takes it up.
  // A search that runs in ranked keys without having been asked for them
  // (SlideSettings::rankedDefault: where they fit, and nowhere else) is the
  // same search by name, and one that runs in other keys under that setting
  // has the name it always had.
  // But for the relaxed puzzle's search, whose keys are the relaxed ranks
  // whether or not ranked keys were asked for: the option plays no part in
  // it and none in its name (Efficiency mode asks for both, and carries on
  // a search saved with the relaxed puzzle alone).
  if ((naming.ranked || space.ranked) && !space.relaxed) {
    f.u32(kRankedFormat);
    f.flag(space.ranked);
  }
  // the relaxed puzzle asked for: the same, whether or not this search is
  // the relaxed puzzle's
  if (naming.relaxed) {
    f.u32(kRelaxedFormat);
    f.flag(space.relaxed);
  }
  // a window of levels asked for: a search of its own, whether or not the
  // tables give it a window (the name follows the options, as Continue's
  // refusal does), so a search that keeps every level never takes it up
  if (naming.window != 0) {
    f.u32(kWindowFormat);
    f.u32(naming.window);
  }
  // a half of a split search: never the search of a whole start, even
  // where the arrangement it goes to is that start's goal
  if (b.part) {
    f.u32(kPartFormat);
  }
  return f.value();
}

// Builds the tables of a search and names it. `form` chooses the tables.
// Nothing when they are made, else why not (NoFit or NotThis). The options
// come as the board's SlideNaming and in no other way (cleanup item 19.1):
// what an option adds to a name here, Continue's refusal compares.
template <class Key>
std::optional<Tabled> nameSpace(const SlideBoard& b, const TableForm& form, NamedSpace<Key>& out) {
  const SlideNaming& naming = b.naming;
  SlideSpace<Key>& space = out.space;
  if (!space.build(b.tray, b.cells, b.outlines, naming.nested, naming.partialNested, b.initial,
                   b.goals, naming.likePiecesApart, naming.verticalMoves, b.stops, form.loose,
                   form.plainKeys, form.pack, form.ranked, form.relaxed)) {
    return Tabled::NoFit;
  }
  if (form.bothEnds && !(space.backMoves && space.singleGoal())) {
    return Tabled::NotThis;
  }
  // Ranked keys that were not asked for by name (SlideSettings::rankedDefault,
  // eachKey's `rank` by triesRanked) are only for a search from both ends:
  // one from the start alone goes on in the keys it had, under the name it
  // had.
  if (form.ranked && !form.relaxed && !naming.ranked &&
      !(space.backMoves && space.singleGoal())) {
    space.unrankedWhy = "the search goes from the start alone";
    return Tabled::NoFit;
  }

  out.problemKey = problemKeyOf(b.puzzle, b.problem);
  out.name = searchKeyOf(b, space, out.problemKey);
  return std::nullopt;
}

// The line for the application's log that names the search a start
// layout runs: the key its arrangements fit (eachKey) and the form of its
// tables.
inline std::string keyNote(unsigned int width, unsigned int bits, bool packed, bool ranked,
                           bool relaxed, const TableForm& form) {
  std::string text =
      "The slide search runs in " + std::to_string(width) + "-bit keys (its arrangements take " +
      std::to_string(bits) + " bits" + (packed ? ", the copies of a piece kept as one number" : "") +
      (relaxed  ? ", relaxed: a small piece alone in a cell is anywhere in it, and each "
                  "arrangement is numbered among those of the blocks and the small pieces' cells"
       : ranked ? ", ranked: each arrangement numbered among those the board's cells can hold"
                : "") +
      ")";
  if (width == 64) {
    text += ": the narrowest key, an arrangement in one machine word";
  } else {
    text += ": an arrangement in " + std::to_string(width / 64) +
            " machine words, so it costs more to sort and to keep than in a narrower key, "
            "and fewer arrangements fit in the search memory";
  }
  if (form.bothEnds || relaxed) {
    text += "; searched from the start and the goal at once";
  } else if (form.loose) {
    text += "; the stops inside a grid cell searched as one";
  }
  return text + ".";
}

// Tries a search in each key that might hold it, the narrowest first, until
// one does more than not fit: attempt(a tag of the key type, pack, ranked,
// relaxed), which tableSearch or tableProbe answers. What the last one
// tried said.
//
// With `relax` (SlideSettings::relaxed, in a search that may go from both
// ends) and no loose stops, the relaxed puzzle first, in 64 bits, its keys
// ranked: a board that has no relaxed search does not fit, and goes on to
// the keys below. With `rank` (SlideSettings::ranked) and no loose stops,
// ranked keys next, in 64 bits: tables with no cell model do not fit them,
// and go on to the keys below. Then a code for each piece in 64 bits, then in 128, as
// ever: those searches are bit for bit what they were. Then the copies of a
// piece as one number (packed keys, SlideSpace::Pack) in 128 bits, and in
// the wider keys, 192, 256 and 512 bits, where a key costs more to sort and
// to keep. Loose stops are never packed, so with them the wider keys hold a
// code for each piece. SlideSearch::packing and minKeyBits are the A/B
// switches.
template <class F>
Tabled eachKey(const SlideSearch& search, bool loose, bool rank, bool relax, F&& attempt) {
  const bool mayPack = !loose && search.packing != SlidePacking::Never;
  const bool always = mayPack && search.packing == SlidePacking::Always;
  Tabled done = Tabled::NoFit;
  const auto tryKey = [&](auto key, unsigned int bits, bool pack, bool ranked,
                          bool relaxed = false) {
    if (done == Tabled::NoFit && bits >= search.minKeyBits) {
      done = attempt(key, pack, ranked, relaxed);
    }
  };
  if (relax && !loose) {
    tryKey(std::type_identity<std::uint64_t>{}, 64, false, true, true);
  }
  if (rank && !loose) {
    tryKey(std::type_identity<std::uint64_t>{}, 64, false, true);
  }
  tryKey(std::type_identity<std::uint64_t>{}, 64, always, false);
#ifdef __SIZEOF_INT128__
  tryKey(std::type_identity<WideKey>{}, 128, always, false);
  if (mayPack && !always) {
    tryKey(std::type_identity<WideKey>{}, 128, true, false);
  }
#else
  tryKey(std::type_identity<BigKey<2>>{}, 128, mayPack, false);
#endif
  tryKey(std::type_identity<BigKey<3>>{}, 192, mayPack, false);
  tryKey(std::type_identity<BigKey<4>>{}, 256, mayPack, false);
  tryKey(std::type_identity<BigKey<8>>{}, 512, mayPack, false);
  return done;
}

// Whether a search is tried as the relaxed puzzle's (eachKey's `relax`):
// asked for, and not held to the start alone (the relaxed puzzle is
// searched from both ends).
inline bool triesRelaxed(const SlideSearch& search) { return search.relaxed && !search.oneEnd; }

// Whether an attempt tries ranked keys before the others (eachKey's `rank`):
// asked for (SlideSettings::ranked); or where they fit by default
// (rankedDefault), which is a search from both ends (nameSpace), so not a
// new search held to the start alone, while a saved one (`savedOnly`) is
// carried on with the goal end it has. The keys without ranks come after in
// eachKey either way, so a search saved in them is found too.
inline bool triesRanked(const SlideSearch& search, bool savedOnly) {
  return search.ranked || (search.rankedDefault && (savedOnly || !search.oneEnd));
}

// What the saved searches of a start say to a search with a window of
// levels asked to begin from a saved search that keeps every level
// (SlideSettings::windowFromSaved), over the tables nameSpace made.
enum class FromSaved : std::uint8_t {
  Off,    // not asked for, or not of this search (a half, no window, no resume)
  Own,    // the search with the window is saved: it is carried on as any is
  Full,   // the search that keeps every level is saved, and the window's is not
  None,   // neither is saved, under these tables
};

// The relaxed puzzle's start is its goal (the two differ only by the stops
// of small pieces alone in their cells): its search ends at once with the
// start alone (tableSearch), whatever is saved, so no saved search is made
// into it: a switch would write the window and leave it behind for nothing,
// and an attempt that only carries a saved search on ends there too, before
// a later key would make another search of that saved one.
template <class Key>
bool relaxedAtGoal(const SlideSpace<Key>& space) {
  return space.relaxed && space.rankedGoal && space.startCanon == *space.rankedGoal;
}

// What the work folder holds for `named`'s search (FromSaved), and the name
// of the search that keeps every level of the same tables in `fullKey`.
template <class Key>
FromSaved savedForWindow(const SlideBoard& b, const NamedSpace<Key>& named,
                         const SlideSearch& search, std::uint64_t& fullKey) {
  if (!search.windowFromSaved || !search.resume || b.part || b.naming.window == 0 ||
      search.workDir.empty()) {
    return FromSaved::Off;
  }
  if (SearchFolder(search.workDir, named.name).exists()) {
    return FromSaved::Own;
  }
  // the same tables (no window plays a part in them), named without one
  SlideNaming keeping = b.naming;
  keeping.window = 0;
  const SlideBoard full{b.puzzle,  b.problem, b.tray,  b.cells, b.outlines,
                        keeping,   b.initial, b.goals, b.stops, b.part};
  fullKey = searchKeyOf(full, named.space, named.problemKey);
  return SearchFolder(search.workDir, fullKey).exists() ? FromSaved::Full : FromSaved::None;
}

// The search that keeps every level of `b`'s start as `keeping` names it
// (no window; or with one, the board's own search with that window, for
// the later relaxed switch: boardWindowSaved), where it is saved: in the
// tables and the key it would have run in, without ranked keys or the
// relaxed puzzle (eachKey, the attempt's form). With it saved, found(its
// NamedSpace) is told and true returned; false when it is not saved.
template <class F>
bool fullSavedAs(const SlideBoard& b, const SlideNaming& keeping, const TableForm& form,
                 const SlideSearch& search, F&& found) {
  SL_ASSERT(!keeping.ranked);
  const SlideBoard full{b.puzzle,  b.problem, b.tray,  b.cells, b.outlines,
                        keeping,   b.initial, b.goals, b.stops, b.part};
  bool saved = false;
  (void)eachKey(search, form.loose, false, false,
                [&]<class Full>(std::type_identity<Full>, bool pack, bool, bool) {
                  TableForm f = form;
                  f.pack = pack;
                  f.ranked = false;
                  f.relaxed = false;
                  NamedSpace<Full> named;
                  if (const std::optional<Tabled> no = nameSpace(full, f, named)) {
                    return *no;
                  }
                  // the first key the tables fit is the one it ran in
                  if (SearchFolder(search.workDir, named.name).exists()) {
                    saved = true;
                    found(named);
                  }
                  return Tabled::Searched;
                });
  return saved;
}

// For a search with ranked keys and a window of levels asked to begin from
// a saved search that keeps every level (FromSaved::None in its own keys):
// the search that keeps every level of the same start without ranked keys
// (fullSavedAs). Where the relaxed puzzle was asked for as well and this
// search is not its (the board has none: Efficiency mode asks for both),
// the search saved without that option is taken too, the one a solve
// without the mode saves; the one named with it comes first.
template <class F>
bool unrankedFullSaved(const SlideBoard& b, const TableForm& form, const SlideSearch& search,
                       F&& found) {
  SlideNaming keeping = b.naming;
  keeping.window = 0;
  keeping.ranked = false;
  if (fullSavedAs(b, keeping, form, search, found)) {
    return true;
  }
  if (!keeping.relaxed) {
    return false;
  }
  keeping.relaxed = false;
  return fullSavedAs(b, keeping, form, search, found);
}

// For the relaxed puzzle's search with a window of levels asked to begin
// from a saved search that keeps every level (FromSaved::None in its own
// keys; docs/SLIDE-RELAXED-SWITCH-PLAN.md): the board's own search of the
// same start, which tells every stop apart, saved without a window, ranked
// keys or the relaxed puzzle (what a solve without Efficiency mode saves),
// in the tables and the key it ran in (fullSavedAs).
template <class F>
bool boardFullSaved(const SlideBoard& b, const TableForm& form, const SlideSearch& search,
                    F&& found) {
  SlideNaming keeping = b.naming;
  keeping.window = 0;
  keeping.ranked = false;
  keeping.relaxed = false;
  return fullSavedAs(b, keeping, form, search, std::forward<F>(found));
}

// The same search saved in ranked keys (decision 0053's follow-up): the
// board's own search of `b`'s start with every level kept, every stop told
// apart, its arrangements keyed by their rank (what a solve without
// Efficiency mode saves where the board has a cell model and the search
// goes from both ends, SlideSettings::rankedDefault; or one asked for
// ranked keys), named without a window or the relaxed puzzle. With it
// saved, found(its NamedSpace) is told and true returned. It comes before
// the search in other keys wherever both are looked for, as it does where a
// saved search is carried on as it is (eachKey). With `window` the same
// search with that window of levels (rankedWindowSaved).
template <class F>
bool rankedFullSaved(const SlideBoard& b, const TableForm& form, const SlideSearch& search,
                     F&& found, unsigned int window = 0) {
  if (search.minKeyBits > 64) {
    return false;
  }
  SlideNaming keeping = b.naming;
  keeping.window = window;
  keeping.relaxed = false;
  const SlideBoard full{b.puzzle,  b.problem, b.tray,  b.cells, b.outlines,
                        keeping,   b.initial, b.goals, b.stops, b.part};
  TableForm f = form;
  f.loose = false;
  f.pack = false;
  f.ranked = true;
  f.relaxed = false;
  NamedSpace<std::uint64_t> named;
  if (nameSpace(full, f, named).has_value() ||
      !SearchFolder(search.workDir, named.name).exists()) {
    return false;
  }
  found(named);
  return true;
}

// For the later relaxed switch (SlideSettings::relaxedFromWindow; docs/
// PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 5) of the relaxed puzzle's search
// `b` with a window of levels: the board's own search of the same start with
// the same window, every stop told apart, named without the relaxed puzzle,
// where it is saved: in ranked keys (rankedWindowSaved: rankedFullSaved's
// tables and key, with the window, what a search with newest moves only
// saves where the board has them), or in the keys of before
// (boardWindowSaved: fullSavedAs, the window made by links from a search
// saved before ranked keys were the default). found(its NamedSpace) is
// told, and true returned, as theirs.
template <class F>
bool rankedWindowSaved(const SlideBoard& b, const TableForm& form, const SlideSearch& search,
                       F&& found) {
  return b.naming.window != 0 &&
         rankedFullSaved(b, form, search, std::forward<F>(found), b.naming.window);
}
template <class F>
bool boardWindowSaved(const SlideBoard& b, const TableForm& form, const SlideSearch& search,
                      F&& found) {
  SlideNaming keeping = b.naming;
  keeping.ranked = false;
  keeping.relaxed = false;
  return b.naming.window != 0 && fullSavedAs(b, keeping, form, search, std::forward<F>(found));
}

// For a search that is not the relaxed puzzle's, named with what it does
// not use asked for: the relaxed puzzle (Efficiency mode, or relaxedPuzzle,
// on a board with no relaxed puzzle), or ranked keys on a board without
// them (a board with no cell model): the name of the search of the same
// tables that keeps every level, named without them, where it is saved (in
// ranked keys rankedFullSaved's search; else the one a solve without them
// saves; the same keys either way, so its levels are linked, as
// FromSaved::Full's are). False where the name is `named`'s own without
// the window (savedForWindow asked that already) or nothing is saved; and
// in an attempt with loose stops (`form`) on a board with none to make
// loose: such an attempt never tries the relaxed puzzle or ranked keys
// (eachKey), and its tables are those of the attempt with the stops apart,
// which tries them, so it would take the saved search that attempt
// switches as asked. (With loose stops the tables are their own, and their
// saved search goes from the start alone: linked, it is refused, and says
// why.)
template <class Key>
bool askedFullLinked(const SlideBoard& b, const TableForm& form, const NamedSpace<Key>& named,
                     const SlideSearch& search, std::uint64_t& fullKey) {
  if (named.space.relaxed || !(b.naming.relaxed || (b.naming.ranked && !named.space.ranked)) ||
      (form.loose && !named.space.loose)) {
    return false;
  }
  SlideNaming keeping = b.naming;
  keeping.window = 0;
  keeping.relaxed = false;
  // (in ranked keys the name is the same asked for or not)
  if (!named.space.ranked) {
    keeping.ranked = false;
  }
  const SlideBoard full{b.puzzle,  b.problem, b.tray,  b.cells, b.outlines,
                        keeping,   b.initial, b.goals, b.stops, b.part};
  fullKey = searchKeyOf(full, named.space, named.problemKey);
  return SearchFolder(search.workDir, fullKey).exists();
}

// Whether the saved search of the name `key` in the work folder is cut for
// a switch (SavedSearch::cutForSwitch).
inline bool savedCutAt(const std::string& workDir, std::uint64_t key) {
  SavedSearch st;
  return readState(SearchFolder(workDir, key).place(), st, false) && st.cutForSwitch;
}

// Whether the saved search a finder (rankedFullSaved and the like) hands
// over is cut for a switch: only a switch carries such a search on, so it is
// taken up before a saved search that keeps every level as it was, where a
// start has both (tableSearch, tableCarry).
template <class Finder>
bool cutFound(Finder&& finder, const SlideSearch& search) {
  bool cut = false;
  (void)finder([&](const auto& full) { cut = savedCutAt(search.workDir, full.name); });
  return cut;
}

// The part of a level's rewrite that is told (SlidePhaseProgress) ends with
// the level, however it ends.
class RecodeTold {
 public:
  explicit RecodeTold(SlidePhaseProgress* tell) : tell_(tell) {}
  RecodeTold(const RecodeTold&) = delete;
  RecodeTold& operator=(const RecodeTold&) = delete;
  ~RecodeTold() {
    if (tell_ != nullptr) {
      tell_->end();
    }
  }

 private:
  SlidePhaseProgress* tell_;
};

// A saved search's level file that is read to be written again: never
// deleted, whatever happens (the set forgets the file before it goes).
template <class Key>
class RecodeKeep {
 public:
  explicit RecodeKeep(levels::KeySet<Key>& set) : set_(set) {}
  RecodeKeep(const RecodeKeep&) = delete;
  RecodeKeep& operator=(const RecodeKeep&) = delete;
  // NOLINTNEXTLINE(bugprone-exception-escape): keepFile forgets the file before it allocates anything (only a bad_alloc could leave it)
  ~RecodeKeep() { set_.keepFile(); }

 private:
  levels::KeySet<Key>& set_;
};

// The level file `in` of a saved search in ranked keys (`from`: the board's
// own puzzle, every stop told apart) written again as the file `out` in the
// relaxed puzzle's keys (`to`), in one pass (decision 0053's follow-up;
// convertToWindow's LevelRecode for windowFromRanked): the relaxed rank of
// an arrangement is its rank without the stops in the empty cells, its last
// digits (CellModel::relaxedOf), and dividing keeps the order, so the keys
// are read in order, each divided, equal neighbors dropped, and written: no
// runs, no sort, no merge, and no disk but the file made, which holds no
// more keys than `in`. What recodeLevel makes of the same level saved in
// other keys, to the byte where the two are written alike. On one thread.
// What `out` came to, or why it could not be made (as recodeLevel: a stop
// is Errc::InvalidState; a key past the board's count, or one that is not
// the rank of an arrangement, is a file that is not that search's,
// Errc::InvalidArgument; keys that do not rise are a damaged file's,
// Errc::IoError). `in` is only read; nothing of `out` is left where it
// fails. `tell` and `gate` as recodeLevel's.
inline Result<RecodedLevel> relaxedLevel(const SlideSpace<std::uint64_t>& from,
                                         const SlideSpace<std::uint64_t>& to,
                                         const std::filesystem::path& in,
                                         const std::filesystem::path& out, int compression,
                                         const StopToken& stop, SlidePhaseProgress* tell,
                                         levels::WriteGate* gate = nullptr) {
  using Key = std::uint64_t;
  const auto stopped = [] { return fail(Errc::InvalidState, "the search was stopped"); };
  SL_ASSERT(from.ranked && !from.relaxed && from.model.has_value());
  SL_ASSERT(to.relaxed && to.model.has_value());
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a ranked space has its model (asserted)
  const CellModel& board = *from.model;
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
  const CellModel& relaxed = *to.model;
  // what the identity rests on, of these two models: the board's ranks are
  // the relaxed puzzle's with the stops' digits below them, no more
  const std::uint64_t divisor = board.relaxedDivisor();
  if (divisor == 0 || board.count() % divisor != 0 || board.count() / divisor != relaxed.count()) {
    return fail(Errc::InvalidArgument,
                "the board's ranks are not the relaxed puzzle's with the stops below them");
  }
  if (stop.stopRequested()) {
    return stopped();
  }
  const RecodeTold told(tell);
  levels::KeySet<Key> source;
  const RecodeKeep<Key> keep(source);
  if (!source.open(in)) {
    return fail(Errc::IoError, "it could not be read, or is not a whole level file");
  }
  if (tell != nullptr) {
    tell->begin(SlidePhase::Merging, source.size());
  }
  const levels::FileOptions options{std::clamp(compression, 0, kMaxCompression),
                                    levels::kLookupChunkBytes, gate};
  // (deleted with `level` on every way out but the last)
  levels::KeySet<Key> level;
  if (!level.create(out, options)) {
    return fail(Errc::IoError, "the file could not be made");
  }
  // a power of two (the Hearts' 4 and 16) is a shift
  const bool shifts = std::has_single_bit(divisor);
  const int shift = std::countr_zero(divisor);
  const std::uint64_t count = board.count();
  levels::KeySet<Key>::Reader reader(source);
  std::vector<Key> keys;
  // Each key above the one before it, as a level holds them; and the first
  // of each block the rank of an arrangement, its rank given back (what
  // recodeLevel's taking apart and making whole checks of every key of a
  // file in other keys). Every key so would take five times the pass (some
  // 200 ns a key against 50, measured on Board 1); a block's keys are its
  // first and the gaps after it, which the file's checksum covers where it
  // is compressed (as it is by default), so a file of another search shows
  // at its first keys, and a damaged one fails that checksum or does not
  // rise.
  std::vector<int> rows(from.n);
  bool read = false;
  Key before = 0;
  bool any = false;
  Key last = 0;
  const std::size_t blocks = source.blocks();
  for (std::size_t b = 0; b < blocks; b++) {
    if (b % kBlocksPerGrab == 0 && stop.stopRequested()) {
      return stopped();
    }
    if (!reader.block(b, keys)) {
      return fail(Errc::IoError, "it could not be read");
    }
    if (tell != nullptr) {
      tell->done.fetch_add(keys.size(), std::memory_order_relaxed);
    }
    if (!keys.empty() && keys[0] < count &&
        (!board.unrank(keys[0], rows.data()) || board.rank(rows.data()) != keys[0])) {
      return fail(Errc::InvalidArgument, "it holds an arrangement the ranked keys cannot tell");
    }
    for (const Key k : keys) {
      if (k >= count) {
        return fail(Errc::InvalidArgument, "it holds a key that is no rank of the board");
      }
      if (read && k <= before) {
        return fail(Errc::IoError, "it could not be read, or is not a whole level file");
      }
      read = true;
      before = k;
      const Key r = shifts ? k >> shift : k / divisor;
      if (!any || r != last) {
        if (!level.add(r)) {
          return fail(Errc::IoError, "the file could not be written");
        }
        last = r;
        any = true;
      }
    }
  }
  if (!reader.ok()) {
    return fail(Errc::IoError, "it could not be read");
  }
  if (stop.stopRequested()) {
    return stopped();
  }
  const bool finished = level.finish();
  const std::uint64_t made = level.size();
  const bool counted = made <= source.size() && (made != 0 || source.size() == 0);
  if (!finished || !counted) {
    return fail(Errc::IoError,
                counted ? std::string("the file could not be written")
                        : std::string("its keys did not come to the arrangements of the relaxed "
                                      "puzzle they stand for"));
  }
  const RecodedLevel written{level.bytes(), made, source.size()};
  level.keepFile();
  return written;
}

// The level file `in` of a saved search over the tables `from`, written
// again as the file `out` in the keys of `to` (convertToWindow's
// LevelRecode): ranked keys, from a search that is not ranked; or the
// relaxed puzzle's, from the board's own search (`to.relaxed`; the tables
// with and without loose stops number the stops alike). Every key taken
// apart into the pieces' positions and made whole in `to`'s keys, on
// `threads` of `pool`, sorted again in runs (in a folder of their own
// beside `out`, gone once the level is whole: they take what the level
// takes again, and more) and merged, equal keys once. What `out` came to,
// or why it could not be made: as many arrangements as `in` holds, or for
// the relaxed puzzle no more and, from a level that has any, at least one
// (the stops of a small piece alone in a cell are one arrangement of it, so
// fewer is right). `in` is only read. A stop of `stop`, a pause as an
// abort, ends it between two grabs of the level's blocks, in its merge or
// between the merge's parts (Errc::InvalidState): nothing of `out` or its
// runs is left. `tell`, when set, hears the level's arrangements as they
// are made whole and then merged (SlidePhase::Merging). `gate`, when set,
// is the tests' full disk for every file written here (the runs and `out`).
template <class From, class To>
Result<RecodedLevel> recodeLevel(const SlideSpace<From>& from, const SlideSpace<To>& to,
                                 const std::filesystem::path& in, const std::filesystem::path& out,
                                 ThreadPool& pool, unsigned int threads, std::uint64_t budget,
                                 int compression, const StopToken& stop,
                                 SlidePhaseProgress* tell, levels::WriteGate* gate = nullptr) {
  const auto stopped = [] { return fail(Errc::InvalidState, "the search was stopped"); };
  if (stop.stopRequested()) {
    return stopped();
  }
  // the part told ends with the level, however it ends
  const RecodeTold told(tell);
  levels::KeySet<From> source;
  // the saved search's file: never deleted, whatever happens here
  const RecodeKeep<From> keep(source);
  if (!source.open(in)) {
    return fail(Errc::IoError, "it could not be read, or is not a whole level file");
  }
  if (tell != nullptr) {
    tell->begin(SlidePhase::Merging, source.size());
  }
  SearchFolder runs{std::string(), 0};
  runs.dir = out;
  runs.dir += ".runs";
  std::error_code ec;
  std::filesystem::remove_all(runs.dir, ec);
  if (!std::filesystem::create_directories(runs.dir, ec) || ec) {
    runs.dir.clear();
    return fail(Errc::IoError, "no folder could be made for its runs");
  }
  const levels::FileOptions options{std::clamp(compression, 0, kMaxCompression),
                                    levels::kLookupChunkBytes, gate};
  SetStore<To> store(runs, budget, 0, nullptr, options);
  const std::uint64_t cap =
      std::max<std::uint64_t>(kPiece * sizeof(To), budget / 2 / (threads + 1));
  std::vector<std::unique_ptr<CacheLineBox<RunBuilder<To>>>> builders;
  for (unsigned int i = 0; i <= threads; i++) {
    builders.push_back(CacheLineBox<RunBuilder<To>>::make(store, cap));
  }
  std::atomic<std::size_t> nextBlock{0};
  std::atomic<bool> failed{false};
  std::atomic<bool> unknown{false};
  pool.run(threads, [&](unsigned int th) {
    RunBuilder<To>& b = builders[th]->value;
    typename levels::KeySet<From>::Reader reader(source);
    std::vector<From> keys;
    std::array<int, CellModel::kMaxPieces> rows{};
    const std::size_t blocks = source.blocks();
    while (!failed.load(std::memory_order_relaxed)) {
      if (stop.stopRequested()) {
        failed.store(true);
        break;
      }
      const std::size_t b0 = nextBlock.fetch_add(kBlocksPerGrab);
      if (b0 >= blocks) {
        break;
      }
      for (std::size_t blk = b0; blk < std::min(b0 + kBlocksPerGrab, blocks); blk++) {
        if (!reader.block(blk, keys)) {
          failed.store(true);
          break;
        }
        if (tell != nullptr) {
          tell->done.fetch_add(keys.size(), std::memory_order_relaxed);
        }
        for (const From k : keys) {
          from.positions(k, rows.data());
          const std::optional<To> made = to.rankOf(rows.data());
          if (!made) {
            // (an arrangement of the saved search the cell model cannot
            // tell: a file that is not that search's)
            unknown.store(true);
            failed.store(true);
            break;
          }
          if (!b.emit(*made)) {
            failed.store(true);
            break;
          }
        }
        if (failed.load(std::memory_order_relaxed)) {
          break;
        }
      }
    }
    if (!failed.load() && !b.finishAll()) {
      failed.store(true);
    }
  });
  if (unknown.load()) {
    return fail(Errc::InvalidArgument, "it holds an arrangement the ranked keys cannot tell");
  }
  if (stop.stopRequested()) {
    return stopped();
  }
  if (failed.load()) {
    return fail(Errc::IoError, store.error.empty() ? std::string("it could not be read")
                                                   : store.error);
  }
  Merge<To> m;
  for (const std::unique_ptr<CacheLineBox<RunBuilder<To>>>& b : builders) {
    m.inputs.insert(m.inputs.end(), b->value.runs.begin(), b->value.runs.end());
    b->value.runs.clear();
  }
  m.kept = true;
  // (a pause ends it as an abort does: nothing made here is kept by a stop)
  m.abort = &stop;
  m.abortOnPause = true;
  m.tell = tell;
  if (!runMerge(m, store, pool, threads)) {
    if (stop.stopRequested()) {
      return stopped();
    }
    return fail(Errc::IoError, store.error.empty() ? std::string("its runs could not be merged")
                                                   : store.error);
  }
  levels::KeySet<To> level;
  if (!level.create(out, options)) {
    return fail(Errc::IoError, "the file could not be made");
  }
  for (SetPtr<To>& part : m.parts) {
    if (stop.stopRequested()) {
      return stopped();
    }
    if (!part->reload() || !level.appendSet(*part)) {
      return fail(Errc::IoError, "the file could not be written");
    }
    part.reset();
  }
  const bool finished = level.finish();
  const std::uint64_t made = level.size();
  // (in the relaxed puzzle's keys the stops of one of its arrangements are
  // one key, merged once: fewer keys, never more, and some from any)
  const bool counted = to.relaxed ? made <= source.size() && (made != 0 || source.size() == 0)
                                  : made == source.size();
  if (!finished || !counted) {
    return fail(Errc::IoError,
                counted      ? std::string("the file could not be written")
                : to.relaxed ? std::string("its keys did not come to the arrangements of the "
                                           "relaxed puzzle they stand for")
                             : std::string("its keys did not come to as many arrangements"));
  }
  const RecodedLevel written{level.bytes(), made, source.size()};
  level.keepFile();
  return written;
}

// The disk the levels of a saved search take while they are written again
// in ranked keys (recodeLevel), from the bytes they take as they are and
// those of the largest: the files written (ranked keys take fewer bytes
// than the keys they are made from, so no more than the files as they are)
// and, while a level is written, its sorted runs and their merge, about
// the level twice again. It bounds the relaxed puzzle's keys as well: they
// are ranks too, of fewer arrangements (CellModel's relaxed model numbers
// the arrangements with a small piece alone in a cell as one), and a level
// written in them holds no more keys than went in, often fewer.
inline std::uint64_t recodeDiskNeed(std::uint64_t bytes, std::uint64_t largest) {
  return bytes + 2 * largest;
}

// The disk the levels of a saved search take while a switch writes them
// again: sorted again in runs (recodeLevel: recodeDiskNeed), or with
// `onePass` (relaxedLevel, from ranked keys: no runs) the files written
// alone, no more than the files as they are.
inline std::uint64_t carryDiskNeed(std::uint64_t bytes, std::uint64_t largest, bool onePass) {
  return onePass ? bytes : recodeDiskNeed(bytes, largest);
}

// The room check of a switch that writes a saved search's levels again
// (windowWrittenAgain), and the same sums for the advice Continue gives
// before it (slideCarryPlan, sliding.resumeAdvice): the disk the levels
// take while they are written (`need`: carryDiskNeed), against the disk the
// search may use in its work folder: the level search's own budget
// (searchDiskFor, nothing of it there yet), held to leave the free space
// asked for (SlideSettings::diskMinFree) on the disk (`bytes`;
// `minFreeHeld` where that is smaller). `leftover`: bytes in the work
// folder that the switch frees before it writes anything, counted as free
// (leftoverMakingBytes: what a switch cut short left behind, which the
// advice sees and the switch itself, asking after it has removed it, does
// not; and what Free Disk and Continue's cut deletes first: switchRoomFor).
struct CarryRoom {
  std::uint64_t need = 0;
  SearchDisk budget;
  std::uint64_t bytes = 1;
  bool minFreeHeld = false;

  [[nodiscard]] bool fits() const { return need <= bytes; }
};

// The bytes the files in the work folder `dir` take, in every folder there,
// a file with several names a share each (the tests' small disk:
// switchCarryRoom).
inline std::uint64_t workFolderBytes(const std::filesystem::path& dir) {
  std::uint64_t bytes = 0;
  std::error_code ec;
  for (std::filesystem::recursive_directory_iterator
           it(dir, std::filesystem::directory_options::skip_permission_denied, ec),
       end;
       !ec && it != end; it.increment(ec)) {
    std::error_code fileEc;
    if (it->is_regular_file(fileEc) && !it->is_symlink(fileEc)) {
      const std::uintmax_t n = it->file_size(fileEc);
      const std::uintmax_t links = it->hard_link_count(fileEc);
      bytes += fileEc ? 0 : n / std::max<std::uintmax_t>(links, 1);
    }
  }
  return bytes;
}

inline CarryRoom carryRoomFor(const SlideSearch& search, std::uint64_t need,
                              std::uint64_t leftover = 0) {
  CarryRoom room;
  room.need = need;
  room.budget = searchDiskFor(search, search.workDir, leftover);
  room.bytes = room.budget.disk.bytes;
  if (search.diskMinFree > 0) {
    if (const std::optional<std::uint64_t> available = availableDiskBytes(search.workDir)) {
      const std::uint64_t free = *available + leftover;
      const std::uint64_t left = free > search.diskMinFree ? free - search.diskMinFree : 0;
      if (left < room.bytes) {
        room.bytes = left;
        room.minFreeHeld = true;
      }
    }
  }
  return room;
}

// carryRoomFor of a switch Free Disk and Continue may cut for (switchRoomFor),
// on the tests' small disk (SlideSettings::pretendDiskBytes) held as well:
// the files of the whole work folder on it, the saved search's among them,
// less `leftover`. (Not carryRoomFor's own: the level search's small disk
// holds its own files alone, and the other switches' tests go by that.)
inline CarryRoom switchCarryRoom(const SlideSearch& search, std::uint64_t need,
                                 std::uint64_t leftover) {
  CarryRoom room = carryRoomFor(search, need, leftover);
  if (search.pretendDiskBytes != 0) {
    const std::uint64_t held = workFolderBytes(search.workDir);
    const std::uint64_t used = held > leftover ? held - leftover : 0;
    room.bytes = std::min(room.bytes, search.pretendDiskBytes - std::min(search.pretendDiskBytes,
                                                                         used));
  }
  return room;
}

// Free Disk and Continue's room (SlideSettings::freeDisk; docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, item 2) for the switch planned as `plan` (planWindow)
// from a saved search that keeps every level, by switchCarryRoom: what the
// switch writes (`writes`: carryDiskNeed of the levels written again, their
// bytes where they are copied, nothing where they are linked), and the room
// the first level the search made then makes takes beside the reserve
// (`firstLevel`), as the level search takes it before anything is measured
// (kLevelWorkRatio), in the most parts the disk may ask for (SlideSettings::
// parts, else kSlideAutoParts): the larger of the ends' newest levels once,
// and a pass's share of the rest. With the saved search as it is
// (`beside`: the switch as without freeDisk, which then has room to go on),
// and with what its cut frees counted as free (`cut`: WindowPlan::cutBytes,
// on the disk the search works on). `leftover` as carryRoomFor takes it;
// `kept`: what a pause kept of the level it cut short in the saved search
// (savedPartsBytes), which the switch drops before it writes whether it
// cuts or not, so it is free beside the saved search too (the cut's bytes
// hold it already: it is no file the cut state names).
// One function for the switch and for what is told of it before.
struct SwitchRoom {
  std::uint64_t writes = 0;
  std::uint64_t firstLevel = 0;
  std::uint64_t need = 0;
  std::uint64_t freed = 0;
  CarryRoom beside;
  CarryRoom cut;
};

inline SwitchRoom switchRoomFor(const SlideSearch& search, const WindowPlan& plan,
                                std::uint64_t writes, std::uint64_t leftover,
                                std::uint64_t kept = 0) {
  SwitchRoom r;
  r.writes = writes;
  std::uint64_t newest = 0;
  for (const WindowLevel& level : plan.levels) {
    if (level.level == plan.state.side[level.side].depth) {
      newest = std::max(newest, level.bytes);
    }
  }
  const unsigned int parts =
      search.parts != 0 ? std::min(search.parts, kSlideMaxParts) : kSlideAutoParts;
  r.firstLevel = search.diskReserve +
                 static_cast<std::uint64_t>((1 + (kLevelWorkRatio - 1) / parts) *
                                            static_cast<double>(newest));
  r.need = writes + r.firstLevel;
  r.freed = plan.cutBytes;
  r.beside = switchCarryRoom(search, r.need, leftover + kept);
  r.cut = switchCarryRoom(search, r.need, leftover + std::max(plan.cutBytes, kept));
  return r;
}

// Why a switch that writes levels of `bytes` again in the relaxed puzzle's
// keys (`relaxed`) or in ranked keys has no room (carryRoomFor), in the
// words the refusal gives, with the limit that holds it; nothing when it
// has.
inline std::optional<std::string> carryRoomWhy(const SlideSearch& search, const CarryRoom& room,
                                               std::uint64_t bytes, bool relaxed) {
  if (room.fits()) {
    return std::nullopt;
  }
  const DiskBudget& disk = room.budget.disk;
  std::string limit;
  if (room.minFreeHeld) {
    limit = "what leaves the " + bytesText(search.diskMinFree) + " asked to be kept free there";
  } else if (disk.heldToFree || disk.automatic) {
    limit = diskBudgetReason(disk);
  } else if (room.budget.byPercent) {
    char percent[32];
    std::snprintf(percent, sizeof(percent), "%g%%", search.diskPercent);
    limit = std::string(percent) + " of the " + bytesText(room.budget.capacity) +
            " disk, as asked";
  } else {
    limit = "the disk budget asked for";
  }
  return "its newest levels, " + bytesText(bytes) + ", have to be written again in " +
         (relaxed ? "the relaxed puzzle's keys" : "ranked keys") + ", which takes up to " +
         bytesText(room.need) + " on the disk, " +
         (relaxed ? bytesText(room.need - room.bytes) + " " : std::string()) + "more than the " +
         bytesText(room.bytes) + " the search may use in " + search.workDir +
         (limit.empty() ? "" : " (" + limit + ")");
}

// Ends a search asked to begin from a saved search that keeps every level
// before it searches anything (SlideSettings::windowFromSaved): why, and
// whether a saved search is there that stays as it is.
inline void refuseFromSaved(SlideSearch& search, const std::string& why, bool saved) {
  search.outcome = SlideOutcome::Disk;
  search.fromSavedRefused = true;
  search.savedUnread = saved;
  search.error = why;
  if (search.onLog) {
    search.onLog(LogLevel::Error, why);
  }
}

// Why the saved search in `full` cannot be carried on with a window of
// levels where a search of its tables goes from the start alone
// (windowFromSaved's refusal, and slideCarryPlan's).
inline std::string fromStartAloneWhy(const std::filesystem::path& full) {
  return "The saved search in " + full.string() +
         " cannot be carried on with a window of levels: it goes from the start alone, and a "
         "window needs a search from both ends. It is kept as it is.";
}

// A switch from a saved search that keeps every level ended by a stop
// before the search with a window of levels was made: Stopped, and saved
// unless it was an abort (the saved search, as it was or as its cut left it,
// is another search's, not this one's to throw away), with `what` told.
inline void switchStopped(SlideSearch& search, const std::string& what) {
  const bool abort = search.stop.kind() == StopKind::Abort;
  search.outcome = SlideOutcome::Stopped;
  search.saved = !abort;
  if (search.onLog) {
    search.onLog(LogLevel::Info,
                 std::string(abort ? "The search was aborted" : "The search stopped") + " " + what);
  }
}

// What Free Disk and Continue did before a switch (freeDiskFirst).
struct FreedFirst {
  // The switch goes on (convertToWindow); false where the run ends here,
  // the search's outcome told (refused, stopped, or too little room after
  // a deletion that failed).
  bool goOn = true;
  // The saved search is cut, by this run or an earlier one (SavedSearch::
  // cutForSwitch).
  bool cut = false;
};

// Free Disk and Continue's steps (1) to (3) (SlideSettings::freeDisk;
// docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, item 2) before windowFromSaved's
// switch from the saved search in `full` into the folder `into`, with the
// window and wall it takes (planWindow); `recode` and `onePass` say what the
// switch writes (carryDiskNeed; nothing where it links, the levels' bytes
// where it copies).
//  - A saved search not cut, with freeDisk (and not keepSaved): checked,
//    nothing changed (planWindow; a refusal there is left to convertToWindow,
//    which makes the same). With room beside it (switchRoomFor) nothing more:
//    the switch as built. Without, and without room once what the cut frees
//    is counted either, refused, every file as it was. Else cut
//    (cutForSwitch): the cut state written and synced, then what it does
//    not name deleted, a stop or a deletion that fails leaving the rest.
//  - A saved search cut by an earlier run (killed, stopped or refused after
//    the cut), whatever freeDisk says: what its state does not name deleted
//    now, then the switch. Never cut again. Where it keeps too few levels
//    for the relaxed puzzle's wall, nothing more is deleted and the switch
//    is refused with SlideSearch::boardWindowWhy: searchTables carries it on
//    as the board's own window.
//  - Anything else: nothing (the switch as built).
// A stop asked for meanwhile ends the run (switchStopped), with the saved
// search as it was or as the cut left it.
inline FreedFirst freeDiskFirst(const std::filesystem::path& full, const std::filesystem::path& into,
                                unsigned int window, unsigned int wallLevels,
                                std::uint64_t problemKey, std::uint64_t fullKey,
                                std::uint64_t windowKey, bool recode, bool onePass,
                                SlideSearch& search) {
  FreedFirst out;
  SavedSearch now;
  out.cut = readState(full, now, false) && now.cutForSwitch;
  if (out.cut) {
    // (told whatever becomes of the switch: the saved search is cut)
    search.cutFrom = full.string();
  } else if (!search.freeDisk || search.keepSaved) {
    return out;
  }
  const auto tell = [&](LogLevel level, const std::string& text) {
    if (search.onLog) {
      search.onLog(level, text);
    }
  };
  const Result<WindowPlan> planned =
      planWindow(full, window, wallLevels, problemKey, fullKey, windowKey);
  if (!planned) {
    if (out.cut && wallLevels != 0 &&
        planWindow(full, window, 0, problemKey, fullKey, windowKey).has_value()) {
      // cut for a switch that takes fewer levels: it has the board's own
      // window, not the relaxed puzzle's wall
      search.boardWindowWhy = "the relaxed puzzle's switch takes levels that the cut did not keep (" +
                              planned.error().message + ").";
      refuseFromSaved(search,
                      "The saved search could not be carried on as the relaxed puzzle's search: " +
                          planned.error().message + ". It is kept as it was cut.",
                      true);
      out.goOn = false;
    }
    return out;
  }
  const WindowPlan& plan = *planned;
  const std::uint64_t writes = recode                   ? carryDiskNeed(plan.bytes, plan.largest, onePass)
                               : search.copySavedLevels ? plan.bytes
                                                        : 0;
  const std::uint64_t leftover = leftoverMakingBytes(into);
  // (here the saved search is not asked to be kept, or is cut: what a pause
  // kept of its level goes before the switch writes, convertToWindow)
  const SwitchRoom room = switchRoomFor(search, plan, writes, leftover, savedPartsBytes(full));
  if (!out.cut) {
    const std::string needs = bytesText(room.need) + " (" + bytesText(writes) +
                              " the switch writes, " + bytesText(room.firstLevel) +
                              " for the first level made after it)";
    if (room.beside.fits()) {
      tell(LogLevel::Debug, "The disk has room for the switch beside the saved search in " +
                                full.string() + ": it needs about " + needs + ", of the " +
                                bytesText(room.beside.bytes) +
                                " the search may use; nothing of it is deleted first.");
      return out;
    }
    if (!room.cut.fits()) {
      // (more room on the disk helps, not a larger budget, where that holds it)
      search.diskHeldToFree = room.cut.budget.disk.heldToFree || room.cut.minFreeHeld;
      refuseFromSaved(search,
                      "The saved search could not be carried on with a window of levels, even "
                      "with its disk freed: the switch needs about " +
                          needs + ", more than the " + bytesText(room.cut.bytes) +
                          " the search may use in " + search.workDir + " with the " +
                          bytesText(plan.cutBytes) +
                          " of the saved search's files that the switch never reads deleted. "
                          "Nothing is deleted: it is kept as it is.",
                      true);
      out.goOn = false;
      return out;
    }
    tell(LogLevel::Info,
         "The disk has no room for the switch beside the saved search in " + full.string() +
             " (it needs about " + needs + ", and the search may use " +
             bytesText(room.beside.bytes) + "): what the switch never reads, " +
             std::to_string(plan.cutFiles.size()) + " files and " + bytesText(plan.cutBytes) +
             " on this disk (its visited sets and the levels below those it takes), is deleted "
             "first. From then on there is no way back to the saved search as it was.");
  }
  const SwitchCut c = cutForSwitch(full, plan, search.stop, search.onCutStep);
  if (!c.written && !out.cut) {
    // nothing changed: stopped before the state, or the state not written
    if (c.stopped) {
      switchStopped(search, "before the saved search in " + full.string() +
                                " was cut for the switch: nothing of it is changed.");
    } else {
      refuseFromSaved(search,
                      "The saved search in " + full.string() + " could not be cut to free its "
                          "disk for the switch: " + c.why + ". Nothing is deleted: it is kept as "
                          "it is.",
                      true);
    }
    out.goOn = false;
    return out;
  }
  const bool before = out.cut;
  out.cut = true;
  search.cutFrom = full.string();
  search.cutFreedBytes += c.freed;
  tell(LogLevel::Info,
       (before ? "The saved search in " + full.string() +
                     " was cut for the switch by an earlier run: "
               : "The saved search in " + full.string() +
                     " is cut for the switch: its state names only the " +
                     std::to_string(plan.levels.size()) + " level files the switch takes, and " ) +
           std::to_string(c.deleted) + (c.deleted == 1 ? " file" : " files") +
           " it does not name " + (before ? "were" : "are") + " deleted now, " +
           bytesText(c.freed) + " freed" +
           (c.left != 0 ? "; " + std::to_string(c.left) + " could not be (" + c.why + ")"
                        : std::string()) +
           (c.stopped ? "; a stop came before the rest" : std::string()) + ".");
  if (c.stopped || search.stop.stopRequested()) {
    switchStopped(search, "after the saved search in " + full.string() +
                              " was cut for the switch: it is kept as the cut left it, and the "
                              "switch is made from it when it is carried on.");
    out.goOn = false;
    return out;
  }
  if (c.left != 0 && !before &&
      !switchCarryRoom(search, room.need, leftover + savedPartsBytes(full)).fits()) {
    refuseFromSaved(search, "The saved search in " + full.string() +
                                " was cut to free its disk for the switch, but " +
                                std::to_string(c.left) +
                                (c.left == 1 ? " file of it" : " files of it") +
                                " could not be deleted (" + c.why +
                                "), and the switch has no room without them. It is kept as the "
                                "cut left it: only the switch carries it on, which deletes them "
                                "first.",
                    true);
    out.goOn = false;
    return out;
  }
  return out;
}

// A folder held in SlideSearch::folderUse while it lives (solve.searchFolders).
class FolderHold {
 public:
  FolderHold(SlideFolderUse* use, std::filesystem::path dir) : use_(use), dir_(std::move(dir)) {
    if (use_ != nullptr) {
      use_->hold(dir_);
    }
  }
  ~FolderHold() {
    if (use_ != nullptr) {
      use_->release(dir_);
    }
  }
  FolderHold(const FolderHold&) = delete;
  FolderHold& operator=(const FolderHold&) = delete;
  FolderHold(FolderHold&&) = delete;
  FolderHold& operator=(FolderHold&&) = delete;

 private:
  SlideFolderUse* use_;
  std::filesystem::path dir_;
};

// The search with a window of levels made from the saved search that keeps
// every level of the name `fullKey` (FromSaved::Full; convertToWindow), in
// its own folder, for the level search to carry on: its levels linked or
// copied, or with `recode` written again in this search's keys (`onePass`
// as windowWrittenAgain takes it); with `wallLevels` above 0 carried on as
// the relaxed puzzle's, each end with its wall (convertToWindow says how).
// With SlideSettings::freeDisk, or from a saved search cut for it, Free Disk
// and Continue's steps come first (freeDiskFirst). False when it is refused
// (refuseFromSaved) or stopped; then nothing of the search with the window
// is left, and the saved search is as it was, or as its cut left it. With
// `fromWindow` the saved search is the board's own with a window of levels
// (windowFromWindow; convertToWindow's `fromWindow`): never cut, so Free
// Disk and Continue plays no part.
template <class Key>
bool windowFromSaved(const NamedSpace<Key>& named, std::uint64_t fullKey, SlideSearch& search,
                     const LevelRecode& recode = {}, unsigned int wallLevels = 0,
                     bool onePass = false, bool fromWindow = false) {
  const SearchFolder fullFolder(search.workDir, fullKey);
  const SearchFolder windowFolder(search.workDir, named.name);
  const std::filesystem::path full = fullFolder.place();
  // The run's from now on: the saved search the switch reads (and Free Disk
  // and Continue cuts), the search it makes, and the folder it is made in
  // while it is made (solve.searchFolders)
  std::optional<FolderHold> making;
  if (search.folderUse != nullptr && fullFolder.hasBase()) {
    search.folderUse->see(full);
    search.folderUse->see(windowFolder.place());
    making.emplace(search.folderUse, makingFolderOf(windowFolder.place()));
  }
  const unsigned int window = windowOf(named.space, search);
  if (window == 0) {
    // a search of these tables goes from the start alone, as the saved one
    // did (loose stops, a goal of more than one arrangement, no moves
    // made backwards)
    refuseFromSaved(search, fromStartAloneWhy(full), true);
    return false;
  }
  const auto began = std::chrono::steady_clock::now();
  const FreedFirst freed =
      fromWindow ? FreedFirst{}
                 : freeDiskFirst(full, windowFolder.place(), window, wallLevels, named.problemKey,
                                 fullKey, named.name, static_cast<bool>(recode), onePass, search);
  if (!freed.goOn) {
    return false;
  }
  // what the saved search is, for the log
  const std::string kept =
      fromWindow ? "The saved search with a window of levels" : "The saved search that keeps every level";
  // (the search made deletes the saved one once it no longer needs it,
  // unless asked to keep it: its state names it from the first. A cut one
  // is named whatever keepSaved says: there is nothing in it to go back to,
  // and the search made must know it came from a cut search, for its guard
  // to go on as the board's own window in a later run: sourceCut)
  const bool freeFull = !search.keepSaved || freed.cut;
  // (What a pause kept of the level it cut short in the saved search,
  // kPartsFile and what it names, is its own and nothing the switch reads:
  // where the search made will delete the saved one, convertToWindow drops
  // it once the switch has its room, their disk the switch's; a cut took
  // it already. Kept, the saved search keeps it, to go on with as it was.)
  const Result<WindowConversion> made =
      convertToWindow(full, windowFolder.place(), window, named.problemKey, fullKey, named.name,
                      search.copySavedLevels, recode, wallLevels, freeFull, fromWindow);
  // what becomes of the saved search, for the log
  const std::string leftAs =
      !freeFull ? ". " + kept + " is left as it was."
                : std::string(freed.cut ? ". What is left of the saved search that kept every "
                                          "level, cut to the levels taken, is left for now"
                                        : ". " + kept + " is left as it was for now") +
                      ": this search deletes it once it no longer needs it, when each of its ends "
                      "has made its first level or, where the two meet before that, the path "
                      "through their meeting is joined" +
                      (search.keepSaved ? " (asked to keep it, but there is nothing in a cut "
                                          "search to go back to)."
                                        : ".");
  // (a cut saved search is carried on by the switch alone)
  const std::string keptAs = freed.cut ? "It is kept as it was cut: only the switch carries it on."
                                       : "It is kept as it is.";
  if (!made && made.error().code == Errc::InvalidState) {
    // Stopped while its levels were written again (recodeLevel): nothing of
    // the search with the window is left, and the saved search that keeps
    // every level is as it was, for the next run to begin from again. An
    // abort leaves it too: it is another search's, not this one's to throw
    // away.
    switchStopped(search, "while the levels of the saved search in " + full.string() +
                              " were written again for a window of levels: nothing of that is "
                              "kept, and the saved search is left as it was" +
                              (freed.cut ? " cut." : "."));
    return false;
  }
  if (!made) {
    refuseFromSaved(search,
                    std::string(fromWindow ? "The saved search could not be carried on as the "
                                             "relaxed puzzle's search: "
                                           : "The saved search could not be carried on with a "
                                             "window of levels: ") +
                        made.error().message + ". " + keptAs,
                    true);
    return false;
  }
  search.convertedFrom = full.string();
  search.convertedWindow = fromWindow ? window : 0;
  if (search.onLog && fromWindow) {
    // the later relaxed switch (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 5)
    const WindowConversion& c = *made;
    SL_ASSERT(named.space.model.has_value());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
    const unsigned int back = wallLevelsFor(*named.space.model, 0);
    search.onLog(
        LogLevel::Info,
        "The saved search in " + full.string() + ", which keeps only its newest " +
            std::to_string(window) + " levels at each end and tells every stop apart (the start end " +
            std::to_string(c.depth[0]) + " moves deep, the goal end " + std::to_string(c.depth[1]) +
            "), is carried on as the relaxed puzzle's search with a window of " +
            std::to_string(window) + " levels in " + windowFolder.place().string() +
            ", from move " + std::to_string(c.depth[0] + c.depth[1]) + ": its window's levels (" +
            std::to_string(c.files) + (c.files == 1 ? " file" : " files") +
            "), which the first level made at each end is looked up in, with no wall below them (" +
            std::to_string(back) + " levels are what that level can come back to; on a board of " +
            std::to_string(named.space.model->emptyCells()) +
            (named.space.model->emptyCells() == 1 ? " empty cell" : " empty cells") +
            " no first level has been found to come back below the window's), " +
            bytesText(c.sourceBytes) + " and " + std::to_string(c.sourceArrangements) +
            " arrangements as they were, written again in the relaxed puzzle's keys as " +
            std::to_string(c.recodedArrangements) + " arrangements, " + bytesText(c.bytes) +
            ", in " + secondsText(std::chrono::steady_clock::now() - began) + leftAs);
  } else if (search.onLog && made->carried) {
    // the relaxed puzzle's search, carried on from the board's own
    // (docs/SLIDE-RELAXED-SWITCH-PLAN.md, item 9)
    const WindowConversion& c = *made;
    search.onLog(
        LogLevel::Info,
        "The saved search in " + full.string() +
            ", which keeps every level and tells every stop apart (the start end " +
            std::to_string(c.depth[0]) + " moves deep, the goal end " + std::to_string(c.depth[1]) +
            "), is carried on as the relaxed puzzle's search with a window of " +
            std::to_string(window) + " levels in " + windowFolder.place().string() +
            ", from move " + std::to_string(c.depth[0] + c.depth[1]) +
            ": the newest levels of each end, " +
            std::to_string(wallLevels) + " at most (" + std::to_string(c.files) +
            (c.files == 1 ? " file, " : " files, ") + std::to_string(c.wall) +
            " of them the wall that the first level made at each end is looked up in), " +
            bytesText(c.sourceBytes) + " and " + std::to_string(c.sourceArrangements) +
            " arrangements as they were, written again in the relaxed puzzle's keys as " +
            std::to_string(c.recodedArrangements) + " arrangements, " + bytesText(c.bytes) +
            ", in " + secondsText(std::chrono::steady_clock::now() - began) + leftAs);
  } else if (search.onLog) {
    const WindowConversion& c = *made;
    search.onLog(
        LogLevel::Info,
        "The saved search in " + full.string() + ", which keeps every level (the start end " +
            std::to_string(c.depth[0]) + " moves deep, the goal end " + std::to_string(c.depth[1]) +
            "), is carried on with a window of " + std::to_string(window) + " levels in " +
            windowFolder.place().string() + ": its newest levels at each end, " +
            std::to_string(c.files) + (c.files == 1 ? " file, " : " files, ") +
            bytesText(c.bytes) +
            (c.recoded != 0 ? ", written again in ranked keys in " +
                                  secondsText(std::chrono::steady_clock::now() - began)
             : c.copied == 0 ? ", linked to its files (no disk taken)"
             : c.copied == c.files
                 ? ", copied (the volume has no links to files)"
                 : ", " + std::to_string(c.copied) + " of them copied") +
            leftAs);
  }
  return true;
}

// windowFromSaved from the saved search `full` in other keys, its levels
// written again in `named`'s keys (recodeLevel) on the search's threads:
// refused before anything is written when the disk the search may take has
// no room for them (recodeDiskNeed against diskBudgetFor), told as the
// taking up of a saved search (SlideSearch::pickingUpSince, and each level
// as a merge), and ended by the search's stop token, a pause or an abort,
// with nothing left of it and the saved search as it was. `wallLevels` 0:
// ranked keys, from a search without them (windowFromUnranked); above 0:
// the relaxed puzzle's, from the board's own search, with that many levels
// an end (windowFromBoard), and SlideSearch::failWriteAt, the tests' full
// disk, counted over all the levels written. With `onePass` (the relaxed
// puzzle's, from the board's own search in ranked keys: windowFromRanked)
// each level is read once in order and written by relaxedLevel: no runs,
// and the room asked is the levels' bytes as they are. `fromWindow` as
// windowFromSaved takes it (windowFromWindow).
template <class Full, class Key>
bool windowWrittenAgain(const NamedSpace<Full>& full, const NamedSpace<Key>& named,
                        SlideSearch& search, unsigned int wallLevels, bool onePass = false,
                        bool fromWindow = false) {
  const bool relaxed = wallLevels != 0;
  SL_ASSERT(!onePass || relaxed);
  std::unique_ptr<ThreadPool> own;
  ThreadPool* pool = search.pool;
  if (pool == nullptr) {
    own = std::make_unique<ThreadPool>(
        search.threads != 0 ? std::min(search.threads, kMaxThreads) : hardwareThreads());
    pool = own.get();
  }
  const unsigned int threads = std::max(
      1U, search.threads != 0 ? std::min(search.threads, pool->cores()) : pool->cores());
  const std::uint64_t budget =
      search.maxMemoryStates != 0 ? search.maxMemoryStates * kLevelStateKeys * sizeof(Key)
                                  : memoryBudget(search.memoryBytes, search.highMemory);
  // the tests' full disk, over every level of the relaxed switch
  levels::WriteGate gate;
  gate.failAt = search.failWriteAt;
  gate.once = search.failWriteOnce;
  LevelRecode recode;
  // (slideCarryPlan asks the same, for the advice before Continue)
  recode.room = [&](std::uint64_t bytes, std::uint64_t largest,
                    std::uint64_t leftover) -> std::optional<std::string> {
    // (asked once convertToWindow has removed what an earlier switch left;
    // `leftover`: what it frees of the saved search before it writes)
    const CarryRoom room = carryRoomFor(search, carryDiskNeed(bytes, largest, onePass), leftover);
    std::optional<std::string> why = carryRoomWhy(search, room, bytes, relaxed);
    if (why) {
      // (more room on the disk helps, not a larger budget)
      search.diskHeldToFree = room.budget.disk.heldToFree || room.minFreeHeld;
    }
    return why;
  };
  // the level written again, for the progress
  recode.writing = [&](const WindowLevel& level, std::size_t done, std::size_t of) {
    if (search.carry != nullptr) {
      search.carry->writing(static_cast<unsigned int>(level.side), level.level,
                            static_cast<unsigned int>(done), static_cast<unsigned int>(of));
    }
  };
  recode.write = [&](const std::filesystem::path& from,
                     const std::filesystem::path& to) -> Result<RecodedLevel> {
    levels::WriteGate* const failing = relaxed && gate.failAt != 0 ? &gate : nullptr;
    if constexpr (std::is_same_v<Full, std::uint64_t> && std::is_same_v<Key, std::uint64_t>) {
      if (onePass) {
        return relaxedLevel(full.space, named.space, from, to, search.compression, search.stop,
                            search.phase, failing);
      }
    }
    return recodeLevel(full.space, named.space, from, to, *pool, threads, budget,
                       search.compression, search.stop, search.phase, failing);
  };
  recode.wrote = [&](const WindowLevel& level, const RecodedLevel& written, std::size_t done,
                     std::size_t of) {
    if (!search.onLog) {
      return;
    }
    if (!relaxed) {
      search.onLog(LogLevel::Debug, "The level " + level.name +
                                        " of the saved search is written again in ranked keys: " +
                                        bytesText(written.bytes) + ", " + bytesText(level.bytes) +
                                        " as it was.");
      return;
    }
    search.onLog(LogLevel::Debug,
                 "Level " + std::to_string(level.level) + " of the " +
                     (level.side == 0 ? "start" : "goal") + " end of the saved search (" +
                     level.name + (level.wall ? ", for the wall" : "") +
                     ") is written again in the relaxed puzzle's keys" +
                     (onePass ? " in one pass" : "") + ": " +
                     std::to_string(written.arrangements) + " arrangements, " +
                     bytesText(written.bytes) + "; " + std::to_string(written.sourceArrangements) +
                     " arrangements, " + bytesText(level.bytes) + " as it was (" +
                     std::to_string(done) + " of " + std::to_string(of) + " levels).");
  };
  // (taking up a saved search: no move is searched yet)
  if (search.pickingUpSince != nullptr) {
    search.pickingUpSince->store(slideClockMs(), std::memory_order_relaxed);
  }
  const bool made =
      windowFromSaved(named, full.name, search, recode, wallLevels, onePass, fromWindow);
  if (search.pickingUpSince != nullptr) {
    search.pickingUpSince->store(0, std::memory_order_relaxed);
  }
  if (search.carry != nullptr) {
    search.carry->wroteAll();
  }
  return made;
}

// windowFromSaved from the saved search `full` without ranked keys
// (unrankedFullSaved), its levels written again in `named`'s ranked keys
// (windowWrittenAgain).
template <class Full, class Key>
bool windowFromUnranked(const NamedSpace<Full>& full, const NamedSpace<Key>& named,
                        SlideSearch& search) {
  return windowWrittenAgain(full, named, search, 0);
}

// windowFromSaved from the board's own saved search `full`, which tells
// every stop apart (boardFullSaved), carried on as the relaxed puzzle's
// search `named` (docs/SLIDE-RELAXED-SWITCH-PLAN.md): each end's newest
// levels, wallLevelsFor of them with SlideSettings::wallExtra (the window's
// and, below them, the wall), written again in the relaxed puzzle's keys
// (windowWrittenAgain), the stops of one relaxed arrangement as one key.
template <class Full, class Key>
bool windowFromBoard(const NamedSpace<Full>& full, const NamedSpace<Key>& named,
                     SlideSearch& search) {
  SL_ASSERT(named.space.relaxed && named.space.model.has_value());
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
  const unsigned int wallLevels = wallLevelsFor(*named.space.model, search.wallExtra);
  return windowWrittenAgain(full, named, search, wallLevels);
}

// windowFromBoard from the board's own saved search in ranked keys
// (rankedFullSaved; decision 0053's follow-up): the same levels, the same
// wall, state and search made, each level written in one pass (relaxedLevel)
// where windowFromBoard sorts it again.
template <class Key>
bool windowFromRanked(const NamedSpace<std::uint64_t>& full, const NamedSpace<Key>& named,
                      SlideSearch& search) {
  SL_ASSERT(named.space.relaxed && named.space.model.has_value());
  SL_ASSERT(full.space.ranked && !full.space.relaxed);
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
  const unsigned int wallLevels = wallLevelsFor(*named.space.model, search.wallExtra);
  return windowWrittenAgain(full, named, search, wallLevels, true);
}

// Why the board's own saved search `from` with a window of levels may not
// be carried on as the relaxed puzzle's search `named` (SlideSettings::
// relaxedFromWindow; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 2): the
// board has more than kSlideRelaxedFromWindowCells empty cells, where the
// window's levels have not been measured to be all its first levels come
// back to. Nothing where it may. Nothing is read: the switch is chosen by
// this alone, before anything of the saved search is looked at.
template <class Key>
std::optional<std::string> relaxedFromWindowWhy(const NamedSpace<Key>& named,
                                                const std::filesystem::path& from,
                                                const SlideSearch& search) {
  SL_ASSERT(named.space.relaxed && named.space.model.has_value());
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model (asserted)
  const std::size_t empty = named.space.model->emptyCells();
  if (empty <= kSlideRelaxedFromWindowCells) {
    return std::nullopt;
  }
  const unsigned int window = windowOf(named.space, search);
  return "The saved search in " + from.string() + " keeps only its newest " +
         std::to_string(window) +
         " levels at each end, and the board has " + std::to_string(empty) +
         " empty cells: carried on as the relaxed puzzle's search, the first level made at each "
         "end would be looked up in those levels alone, where it can come back to " +
         std::to_string(empty + 3) + ", and on a board of more than " +
         std::to_string(kSlideRelaxedFromWindowCells) +
         " empty cells the levels a search with a window keeps have not been found to be enough. "
         "It is kept as it is: carry it on as it is, or solve the relaxed puzzle from the first "
         "move.";
}

// The later relaxed switch (SlideSettings::relaxedFromWindow; docs/
// PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 5): the board's own saved search
// `from` with a window of levels (rankedWindowSaved, or boardWindowSaved in
// the keys of before) carried on as the relaxed puzzle's search `named`.
// Refused with why, nothing read or changed, on a board of more than
// kSlideRelaxedFromWindowCells empty cells (relaxedFromWindowWhy); else
// each end's window levels written again in the relaxed puzzle's keys
// (windowWrittenAgain: in one pass from ranked keys, sorted again from the
// keys of before), with no wall below them: the first level made at each
// end is looked up in the window's levels (wallLook: no guard where the
// window is no more than the levels that level can come back to, as the
// window of 3 always is). The state is BTSLSV08, each end's cut its depth.
template <class Full, class Key>
bool windowFromWindow(const NamedSpace<Full>& from, const NamedSpace<Key>& named,
                      SlideSearch& search) {
  if (const std::optional<std::string> why =
          relaxedFromWindowWhy(named, SearchFolder(search.workDir, from.name).place(), search)) {
    refuseFromSaved(search, *why, true);
    return false;
  }
  // (a window of 0, a search from the start alone, windowFromSaved refuses)
  const unsigned int window = std::max(windowOf(named.space, search), kSlideMinWindow);
  return windowWrittenAgain(from, named, search, window, from.space.ranked, true);
}

// The slide search over position tables: a move is a flood fill over the
// piece's own positions against a bit mask of the cells the others cover.
// It goes level by level (LevelSearch). `form` chooses the search
// (nameSpace). With `savedOnly` only a saved search is carried on (with
// SlideSettings::windowFromSaved, one that keeps every level as well).
template <class Key>
Tabled tableSearch(const SlideBoard& b, const TableForm& form, bool savedOnly,
                   SlideSearch& search, std::vector<SlideState>& path) {
  NamedSpace<Key> named;
  if (const std::optional<Tabled> no = nameSpace(b, form, named)) {
    // ranked keys asked for, and the board has none: the search goes on in
    // the keys it has without them (eachKey), and says why as it begins;
    // the same of the relaxed puzzle
    if (form.relaxed) {
      if (search.unrelaxedWhy.empty()) {
        search.unrelaxedWhy = named.space.unrelaxedWhy;
      }
    } else if (form.ranked && search.unrankedWhy.empty()) {
      search.unrankedWhy = named.space.unrankedWhy;
    }
    return *no;
  }
  const SlideSpace<Key>& space = named.space;
  std::uint64_t fullKey = 0;
  // (no switch where the relaxed puzzle's start is its goal: relaxedAtGoal)
  switch (relaxedAtGoal(space) ? FromSaved::Off : savedForWindow(b, named, search, fullKey)) {
    case FromSaved::Full:
      if (!windowFromSaved(named, fullKey, search)) {
        return Tabled::Searched;
      }
      break;
    case FromSaved::None: {
      // The relaxed puzzle: the board's own search, which tells every stop
      // apart, may be saved with every level kept; this search is then
      // carried on from it (docs/SLIDE-RELAXED-SWITCH-PLAN.md). Its levels
      // are not the relaxed puzzle's levels, but told relaxed they are
      // what this search goes outward from: each end's newest, written
      // again in these keys, those below the window as the wall its first
      // level is looked up in. Refused (no room, a file that cannot be
      // written) or stopped, the run ends here: it never goes on to the
      // ranked keys below, which would make another search of that saved
      // one.
      // Ranked keys: the search that keeps every level may be saved without
      // them, its levels to be written again in these keys.
      // The board's own search saved in ranked keys (rankedDefault) comes
      // first for each: carried on as the relaxed puzzle's in one pass
      // (windowFromRanked), and made into a window of ranked keys by links.
      // Levels are written again in ranked keys only where those were asked
      // for by name: a search in them by default (rankedDefault) leaves a
      // saved search without them to the keys it has (the attempts after
      // this one link its levels).
      // A saved search cut for a switch (SlideSettings::freeDisk) comes
      // first wherever the other is saved too (cutFound).
      bool recoded = false;
      if constexpr (std::is_same_v<Key, std::uint64_t>) {
        if (space.relaxed) {
          bool made = false;
          const auto ranked = [&](auto&& found) {
            return rankedFullSaved(b, form, search, found);
          };
          const auto board = [&](auto&& found) { return boardFullSaved(b, form, search, found); };
          const auto fromBoard = [&](const auto& full) {
            made = windowFromBoard(full, named, search);
          };
          // The later relaxed switch (SlideSettings::relaxedFromWindow): the
          // board's own search with this window, ranked first, before a
          // search that keeps every level (less deep than it). Refused (3 or
          // more empty cells, a meeting) or stopped, the run ends here too.
          const auto fromWindow = [&](const auto& w) {
            made = windowFromWindow(w, named, search);
          };
          if (search.relaxedFromWindow &&
              (rankedWindowSaved(b, form, search, fromWindow) ||
               boardWindowSaved(b, form, search, fromWindow))) {
            if (!made) {
              return Tabled::Searched;
            }
            recoded = true;
          } else if (cutFound(board, search) && !cutFound(ranked, search)) {
            recoded = board(fromBoard);
          } else {
            recoded = ranked([&](const auto& full) { made = windowFromRanked(full, named, search); });
            if (!recoded) {
              recoded = board(fromBoard);
            }
          }
          if (recoded && !made) {
            return Tabled::Searched;
          }
        } else if (space.ranked) {
          bool made = false;
          std::uint64_t linkedKey = 0;
          const bool linked = askedFullLinked(b, form, named, search, linkedKey);
          const auto unranked = [&](auto&& found) {
            return unrankedFullSaved(b, form, search, found);
          };
          const auto fromUnranked = [&](const auto& full) {
            made = windowFromUnranked(full, named, search);
          };
          if (b.naming.ranked && (!linked || !savedCutAt(search.workDir, linkedKey)) &&
              cutFound(unranked, search)) {
            recoded = unranked(fromUnranked);
          } else if (linked) {
            recoded = true;
            made = windowFromSaved(named, linkedKey, search);
          } else if (b.naming.ranked) {
            recoded = unranked(fromUnranked);
          }
          if (recoded && !made) {
            return Tabled::Searched;
          }
        }
      }
      // In keys of neither kind, named with them asked for (on a board with
      // no cell model: Efficiency mode, relaxedPuzzle, ranked): the search
      // saved without them, in the same keys, made into the window by links.
      if (!recoded && !space.relaxed && !space.ranked) {
        std::uint64_t linkedKey = 0;
        if (askedFullLinked(b, form, named, search, linkedKey)) {
          if (!windowFromSaved(named, linkedKey, search)) {
            return Tabled::Searched;
          }
          recoded = true;
        }
      }
      if (recoded) {
        break;
      }
      // asked to carry a saved search on: never a search from the first
      // move in its place (a later form of the tables may have one saved)
      if (savedOnly) {
        return Tabled::NoFit;
      }
      refuseFromSaved(search,
                      "There is no saved search of this start to carry on with a window of "
                      "levels: none that keeps every level, from both ends with nested slides, "
                      "and none with the window, in " +
                          search.workDir + ".",
                      false);
      return Tabled::Searched;
    }
    case FromSaved::Off:
    case FromSaved::Own:
      break;
  }
  // (where the relaxed puzzle's start is its goal its search is over at once,
  // whatever is saved: relaxedAtGoal)
  if (savedOnly && !relaxedAtGoal(named.space) &&
      !SearchFolder(search.workDir, named.name).exists()) {
    return Tabled::NoFit;
  }
  search.looseStops = space.loose;
  search.keyWidth = static_cast<unsigned int>(8 * sizeof(Key));
  search.keyBits = space.keyBits;
  search.packedKeys = space.packed;
  search.rankedKeys = space.ranked;
  search.relaxedSearch = space.relaxed;
  if (space.relaxed) {
    search.unrelaxedWhy.clear();
  }
  if (space.ranked) {
    search.unrankedWhy.clear();
  }
  if (search.relaxed && !space.relaxed && search.unrelaxedWhy.empty()) {
    search.unrelaxedWhy = search.oneEnd ? "the search goes from the start alone"
                          : space.loose ? "the stops inside a grid cell are searched as one "
                                          "(loose stops), from the start alone"
                                        : "the board has no cell model";
  }
  if ((search.ranked || search.rankedDefault) && !space.ranked && search.unrankedWhy.empty()) {
    // (the tables a search from the start alone has: never ranked). Of the
    // default alone, with nothing said yet: the ranked keys before these
    // were made (a board with no cell model, or a search from the start
    // alone, says so in nameSpace), and found nothing saved in them, so
    // this is a search saved in the keys of before, carried on in them.
    search.unrankedWhy = space.loose ? "the stops inside a grid cell are searched as one "
                                       "(loose stops), from the start alone"
                         : search.oneEnd && !search.ranked
                             ? "the search goes from the start alone"
                         : !search.ranked
                             ? "the search was saved in the keys of before, and is carried on in "
                               "them"
                             : "the board has no cell model";
  }
  if (search.onLog) {
    if (search.relaxed && !space.relaxed) {
      search.onLog(LogLevel::Info,
                   "The search is not the relaxed puzzle's: " + search.unrelaxedWhy + ".");
    }
    if (search.ranked && !space.ranked) {
      search.onLog(LogLevel::Info, "The keys are not ranked: " + search.unrankedWhy + ".");
    } else if (search.rankedDefault && !space.ranked) {
      // (not asked for: the search runs as it always did, and says so only
      // to who reads the debug lines)
      search.onLog(LogLevel::Debug,
                   "The keys are not ranked, as they are where a board of grid cells is "
                   "searched from both ends: " +
                       search.unrankedWhy + ".");
    }
    search.onLog(LogLevel::Info, keyNote(search.keyWidth, space.keyBits, space.packed,
                                         space.ranked, space.relaxed, form));
    if (space.ranked) {
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a ranked space has its model
      search.onLog(LogLevel::Debug, "The board's cell model: " + space.model->describe() + ".");
    }
  }

  // The relaxed puzzle's start is its goal where the two differ only by the
  // stops of small pieces alone in their cells: no move of the relaxed
  // puzzle, and nothing to search (the path is the start alone).
  if (relaxedAtGoal(space)) {
    search.outcome = SlideOutcome::Found;
    search.depth = 0;
    path.assign(1, space.stateOf(space.startRows.data()));
    if (search.onLog) {
      search.onLog(LogLevel::Info, "The relaxed puzzle's start is its goal: no moves.");
    }
    return Tabled::Searched;
  }

  std::vector<Key> chain;
  LevelSearch<Key> level(space, search, named.problemKey, named.name);
  level.run(chain);
  if (!chain.empty()) {
    chainToPath(space, chain, path);
  }
  return Tabled::Searched;
}

// What tableSearch would do with the same arguments, nothing searched:
// Searched where it would search (with `savedOnly`, carry a saved search
// on). With `savedOnly` and `folder` given, the folder of the saved search
// found is told where it is the search's own or the one that keeps every
// level it would be made from (left as it is where a linked one is found:
// those are only looked for with windowFromSaved).
template <class Key>
Tabled tableProbe(const SlideBoard& b, const TableForm& form, bool savedOnly,
                  const SlideSearch& search, std::string* folder = nullptr) {
  NamedSpace<Key> named;
  if (const std::optional<Tabled> no = nameSpace(b, form, named)) {
    return *no;
  }
  // (a saved search that keeps every level, made into one with a window:
  // with ranked keys also one saved without them, and for the relaxed
  // puzzle the board's own, or with relaxedFromWindow its window)
  std::uint64_t fullKey = 0;
  if (savedOnly && !relaxedAtGoal(named.space)) {
    const FromSaved saved = savedForWindow(b, named, search, fullKey);
    if (saved == FromSaved::Full) {
      if (folder != nullptr) {
        *folder = SearchFolder(search.workDir, fullKey).place().string();
      }
      return Tabled::Searched;
    }
    if constexpr (std::is_same_v<Key, std::uint64_t>) {
      std::uint64_t linkedKey = 0;
      if (saved == FromSaved::None &&
          (named.space.relaxed
               ? rankedFullSaved(b, form, search, [](const auto&) {}) ||
                     boardFullSaved(b, form, search, [](const auto&) {}) ||
                     (search.relaxedFromWindow &&
                      (rankedWindowSaved(b, form, search, [](const auto&) {}) ||
                       boardWindowSaved(b, form, search, [](const auto&) {})))
               : named.space.ranked &&
                     (askedFullLinked(b, form, named, search, linkedKey) ||
                      (b.naming.ranked &&
                       unrankedFullSaved(b, form, search, [](const auto&) {}))))) {
        return Tabled::Searched;
      }
    }
    std::uint64_t plainKey = 0;
    if (saved == FromSaved::None && !named.space.relaxed && !named.space.ranked &&
        askedFullLinked(b, form, named, search, plainKey)) {
      return Tabled::Searched;
    }
  }
  // (where the relaxed puzzle's start is its goal its search is over at once,
  // whatever is saved: relaxedAtGoal)
  if (savedOnly && !relaxedAtGoal(named.space)) {
    const SearchFolder own(search.workDir, named.name);
    if (!own.exists()) {
      return Tabled::NoFit;
    }
    if (folder != nullptr) {
      *folder = own.place().string();
    }
  }
  return Tabled::Searched;
}

// What windowFromSaved would make of the saved search `fullKey` for
// `named`'s search, nothing written (slideCarryPlan): the window, the plan
// convertToWindow makes (planWindow) and, for levels written again
// (`recode`), the room check windowWrittenAgain makes, each by the same
// function; `onePass` as windowWrittenAgain takes it. `wallLevels` as
// windowFromSaved takes it. What an earlier switch that was cut short left
// in the folder the switch is made in (`<into>.making`) counts as free
// here: the switch removes it before it asks for room. So does what a pause
// kept of the level it cut short in the saved search (savedPartsBytes),
// where the switch drops it before it writes (not asked to keep the saved
// search: convertToWindow's `freeFull`). With `fromWindow`
// the later relaxed switch (windowFromWindow): its refusal first, and no
// Free Disk and Continue (nothing of a window is cut).
template <class Key>
void planCarry(const NamedSpace<Key>& named, std::uint64_t fullKey, const SlideSearch& search,
               SlideCarryOn kind, bool recode, unsigned int wallLevels, SlideCarryPlan& plan,
               bool onePass = false, bool fromWindow = false) {
  const std::filesystem::path full = SearchFolder(search.workDir, fullKey).place();
  plan = SlideCarryPlan{};
  const unsigned int window = windowOf(named.space, search);
  if (window == 0) {
    plan.why = fromStartAloneWhy(full);
    return;
  }
  if (fromWindow) {
    if (std::optional<std::string> why = relaxedFromWindowWhy(named, full, search)) {
      plan.why = std::move(*why);
      return;
    }
  }
  const Result<WindowPlan> made = planWindow(full, window, wallLevels, named.problemKey, fullKey,
                                             named.name, fromWindow);
  if (!made) {
    plan.why = std::string(fromWindow ? "The saved search could not be carried on as the relaxed "
                                        "puzzle's search: "
                                      : "The saved search could not be carried on with a window "
                                        "of levels: ") +
               made.error().message + ". It is kept as it is.";
    return;
  }
  plan.carryOn = kind;
  plan.from = full.string();
  plan.into = SearchFolder(search.workDir, named.name).place().string();
  plan.depth = {made->state.side[0].depth, made->state.side[1].depth};
  plan.window = made->sourceWindow;
  plan.bytes = made->bytes;
  for (const WindowLevel& level : made->levels) {
    plan.levels.push_back(SlideCarryLevel{level.side, level.level, level.bytes, level.wall});
  }
  const std::uint64_t leftover = leftoverMakingBytes(plan.into);
  const std::uint64_t kept =
      !search.keepSaved || made->state.cutForSwitch ? savedPartsBytes(full) : 0;
  if (recode) {
    const CarryRoom room =
        carryRoomFor(search, carryDiskNeed(made->bytes, made->largest, onePass), leftover + kept);
    plan.room = room.need;
    plan.roomFree = room.bytes;
    plan.roomWhy = carryRoomWhy(search, room, made->bytes, kind == SlideCarryOn::Relaxed)
                       .value_or(std::string());
  }
  if (fromWindow) {
    return;
  }
  // Free Disk and Continue's room, as freeDiskFirst sums it before it cuts
  const std::uint64_t writes = recode                   ? carryDiskNeed(made->bytes, made->largest, onePass)
                               : search.copySavedLevels ? made->bytes
                                                        : 0;
  // (Free Disk and Continue never keeps the saved search)
  const SwitchRoom room = switchRoomFor(search, *made, writes, leftover, savedPartsBytes(full));
  SlideFreeDisk free;
  free.cuts = made->state.cutForSwitch || !room.beside.fits();
  const CarryRoom& has = free.cuts ? room.cut : room.beside;
  free.helps = has.fits();
  free.freesBytes = made->cutBytes;
  free.needBytes = room.need;
  free.roomBytes = has.bytes;
  free.window = window;
  plan.freeDisk = free;
}

// What tableSearch with the same arguments would make of a saved search
// that keeps every level (SlideSettings::windowFromSaved), nothing searched
// or written: `plan` told where it would make the search with a window from
// one, and Searched returned where tableSearch would search (carry a saved
// search on, make one from a saved one, refuse, or begin afresh), as
// tableProbe answers. Each branch is tableSearch's.
template <class Key>
Tabled tableCarry(const SlideBoard& b, const TableForm& form, bool savedOnly,
                  const SlideSearch& search, SlideCarryPlan& plan) {
  NamedSpace<Key> named;
  if (const std::optional<Tabled> no = nameSpace(b, form, named)) {
    return *no;
  }
  std::uint64_t fullKey = 0;
  switch (relaxedAtGoal(named.space) ? FromSaved::Off : savedForWindow(b, named, search, fullKey)) {
    case FromSaved::Full:
      planCarry(named, fullKey, search, SlideCarryOn::Linked, false, 0, plan);
      return Tabled::Searched;
    case FromSaved::None: {
      if constexpr (std::is_same_v<Key, std::uint64_t>) {
        const SlideSpace<Key>& space = named.space;
        bool found = false;
        // (a saved search cut for a switch first, as tableSearch takes it)
        if (space.relaxed) {
          // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a relaxed space has its model
          const unsigned int wallLevels = wallLevelsFor(*space.model, search.wallExtra);
          const auto ranked = [&](auto&& f) { return rankedFullSaved(b, form, search, f); };
          const auto board = [&](auto&& f) { return boardFullSaved(b, form, search, f); };
          const auto fromBoard = [&](const auto& full) {
            planCarry(named, full.name, search, SlideCarryOn::Relaxed, true, wallLevels, plan);
          };
          // (the later relaxed switch first, with its window as the levels taken)
          const auto fromWindow = [&](const auto& w) {
            planCarry(named, w.name, search, SlideCarryOn::Relaxed, true,
                      std::max(windowOf(space, search), kSlideMinWindow), plan, w.space.ranked,
                      true);
          };
          if (search.relaxedFromWindow && (rankedWindowSaved(b, form, search, fromWindow) ||
                                           boardWindowSaved(b, form, search, fromWindow))) {
            found = true;
          } else if (cutFound(board, search) && !cutFound(ranked, search)) {
            found = board(fromBoard);
          } else {
            found = ranked([&](const auto& full) {
              planCarry(named, full.name, search, SlideCarryOn::Relaxed, true, wallLevels, plan,
                        true);
            });
            if (!found) {
              found = board(fromBoard);
            }
          }
        } else if (space.ranked) {
          std::uint64_t linkedKey = 0;
          const bool linked = askedFullLinked(b, form, named, search, linkedKey);
          const auto unranked = [&](auto&& f) { return unrankedFullSaved(b, form, search, f); };
          const auto fromUnranked = [&](const auto& full) {
            planCarry(named, full.name, search, SlideCarryOn::Ranked, true, 0, plan);
          };
          if (b.naming.ranked && (!linked || !savedCutAt(search.workDir, linkedKey)) &&
              cutFound(unranked, search)) {
            found = unranked(fromUnranked);
          } else if (linked) {
            found = true;
            planCarry(named, linkedKey, search, SlideCarryOn::Linked, false, 0, plan);
          } else if (b.naming.ranked) {
            found = unranked(fromUnranked);
          }
        }
        if (found) {
          return Tabled::Searched;
        }
      }
      // (in keys of neither kind: the search saved without them asked for)
      if (std::uint64_t linkedKey = 0; !named.space.relaxed && !named.space.ranked &&
                                       askedFullLinked(b, form, named, search, linkedKey)) {
        planCarry(named, linkedKey, search, SlideCarryOn::Linked, false, 0, plan);
        return Tabled::Searched;
      }
      if (savedOnly) {
        return Tabled::NoFit;
      }
      // refused: nothing saved to carry on
      return Tabled::Searched;
    }
    case FromSaved::Own: {
      // the search with the window is saved, made from a saved search that
      // keeps every level where that is still saved beside it: what the
      // switch took it from (the same tables named without the window, or
      // as tableSearch's FromSaved::None finds one)
      const SearchFolder own(search.workDir, named.name);
      SlideNaming keeping = b.naming;
      keeping.window = 0;
      const SlideBoard unwindowed{b.puzzle,  b.problem, b.tray,  b.cells, b.outlines,
                                  keeping,   b.initial, b.goals, b.stops, b.part};
      const SearchFolder same(search.workDir,
                              searchKeyOf(unwindowed, named.space, named.problemKey));
      std::string from = same.exists() ? same.place().string() : std::string();
      if constexpr (std::is_same_v<Key, std::uint64_t>) {
        const auto take = [&](const auto& full) {
          from = SearchFolder(search.workDir, full.name).place().string();
        };
        std::uint64_t linkedKey = 0;
        // (made by the later relaxed switch: the search with the window its
        // state names, while it is still to delete it and it is there)
        SavedSearch ownState;
        if (from.empty() && named.space.relaxed && readState(own.place(), ownState, true) &&
            ownState.source.toFree && ownState.source.window != 0 &&
            SearchFolder(search.workDir, ownState.source.searchKey).exists()) {
          from = SearchFolder(search.workDir, ownState.source.searchKey).place().string();
          plan.madeFromWindow = ownState.source.window;
        }
        if (from.empty() && named.space.relaxed) {
          if (!rankedFullSaved(b, form, search, take)) {
            (void)boardFullSaved(b, form, search, take);
          }
        } else if (from.empty() && named.space.ranked) {
          if (askedFullLinked(b, form, named, search, linkedKey)) {
            from = SearchFolder(search.workDir, linkedKey).place().string();
          } else if (b.naming.ranked) {
            (void)unrankedFullSaved(b, form, search, take);
          }
        }
      }
      if (std::uint64_t plainKey = 0; from.empty() && !named.space.relaxed &&
                                      !named.space.ranked &&
                                      askedFullLinked(b, form, named, search, plainKey)) {
        from = SearchFolder(search.workDir, plainKey).place().string();
      }
      if (!from.empty()) {
        plan.madeFrom = std::move(from);
        plan.madeInto = own.place().string();
      }
      break;
    }
    case FromSaved::Off:
      break;
  }
  // (where the relaxed puzzle's start is its goal its search is over at once,
  // whatever is saved: relaxedAtGoal)
  if (savedOnly && !relaxedAtGoal(named.space) &&
      !SearchFolder(search.workDir, named.name).exists()) {
    return Tabled::NoFit;
  }
  return Tabled::Searched;
}

// The 128-bit key: the compiler's own where it has one.
#ifdef __SIZEOF_INT128__
using Key128 = WideKey;
#else
using Key128 = BigKey<2>;
#endif

// Each key's searches are compiled in its own file (sliding_search_<bits>.cpp).
extern template Tabled tableSearch<std::uint64_t>(const SlideBoard&, const TableForm&, bool,
                                            SlideSearch&, std::vector<SlideState>&);
extern template Tabled tableProbe<std::uint64_t>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, std::string*);
extern template Tabled tableCarry<std::uint64_t>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, SlideCarryPlan&);
extern template std::optional<Tabled> nameSpace<std::uint64_t>(const SlideBoard&, const TableForm&,
                                                         NamedSpace<std::uint64_t>&);
extern template Tabled tableSearch<Key128>(const SlideBoard&, const TableForm&, bool,
                                            SlideSearch&, std::vector<SlideState>&);
extern template Tabled tableProbe<Key128>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, std::string*);
extern template Tabled tableCarry<Key128>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, SlideCarryPlan&);
extern template std::optional<Tabled> nameSpace<Key128>(const SlideBoard&, const TableForm&,
                                                         NamedSpace<Key128>&);
extern template Tabled tableSearch<BigKey<3>>(const SlideBoard&, const TableForm&, bool,
                                            SlideSearch&, std::vector<SlideState>&);
extern template Tabled tableProbe<BigKey<3>>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, std::string*);
extern template Tabled tableCarry<BigKey<3>>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, SlideCarryPlan&);
extern template std::optional<Tabled> nameSpace<BigKey<3>>(const SlideBoard&, const TableForm&,
                                                         NamedSpace<BigKey<3>>&);
extern template Tabled tableSearch<BigKey<4>>(const SlideBoard&, const TableForm&, bool,
                                            SlideSearch&, std::vector<SlideState>&);
extern template Tabled tableProbe<BigKey<4>>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, std::string*);
extern template Tabled tableCarry<BigKey<4>>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, SlideCarryPlan&);
extern template std::optional<Tabled> nameSpace<BigKey<4>>(const SlideBoard&, const TableForm&,
                                                         NamedSpace<BigKey<4>>&);
extern template Tabled tableSearch<BigKey<8>>(const SlideBoard&, const TableForm&, bool,
                                            SlideSearch&, std::vector<SlideState>&);
extern template Tabled tableProbe<BigKey<8>>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, std::string*);
extern template Tabled tableCarry<BigKey<8>>(const SlideBoard&, const TableForm&, bool,
                                           const SlideSearch&, SlideCarryPlan&);
extern template std::optional<Tabled> nameSpace<BigKey<8>>(const SlideBoard&, const TableForm&,
                                                         NamedSpace<BigKey<8>>&);

}  // namespace sl::sliding::detail
