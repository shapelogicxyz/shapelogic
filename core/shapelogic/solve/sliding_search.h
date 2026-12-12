// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The slide search: the fewest moves that take the pieces of a sliding
/// puzzle from a start layout to the goal, and the routes the moves take.
///
/// One move is one piece going anywhere it can reach while the others stay
/// put, round corners included; with nested slides a piece may carry what
/// is nested in its outline. A piece stays in its layer; with vertical
/// moves, on a tray more than one layer deep, it may also go up and down
/// (lifted out of a box and put back elsewhere). The search (the Sliding
/// Puzzle Solver) has no limit on the arrangements it visits: it goes
/// breadth first, level by level, every level a sorted set that lives in
/// memory while the memory budget allows and in a file otherwise, spreads
/// each level over threads, searches from the goal too once a level is wide
/// (when the goal is one arrangement; with nested slides from the first
/// level, where the moves can be made backwards), and is saved when it is
/// stopped so that a search of the same start carries it on. It finds a
/// path with the fewest moves, the same every run, or proves there is none.
///
/// Ported from src/lib/sliding.{h,cpp} (the search, routes and outcomes;
/// the tray model is shapelogic/model/sliding.h). The original's Fast and Deep
/// solvers, which stopped at 250,000 and 1,000,000 arrangements, and its
/// queue search are not kept. The original's environment switches are
/// options here: SHAPELOGIC_SLIDE_LEGACY (legacy),
/// SHAPELOGIC_NO_SLIDE_SYMMETRY (likePiecesApart), SHAPELOGIC_SLIDE_TRACE
/// (onLevel), and
/// SHAPELOGIC_SLIDE_DIR and SHAPELOGIC_SLIDE_DISK_GB (workDir, diskBudget,
/// which the CLI and the engine set).

#include "shapelogic/base/error.h"
#include "shapelogic/base/log_line.h"
#include "shapelogic/base/memory_share.h"
#include "shapelogic/base/search_memory.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/solve/slide_forecast.h"
#include "shapelogic/solve/slide_phase.h"
#include "shapelogic/model/disassembly.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sl {
class Assembly;
class DisasmToMoves;
class Problem;
class Puzzle;
class SearchSample;
class ThreadPool;
}  // namespace sl

namespace sl::sliding {

/// A shift of a piece or a group of pieces in cells, (dx, dy, dz).
using SlideShift = std::array<int, 3>;

/// How a slide search ended.
enum class SlideOutcome : std::uint8_t {
  Found,    ///< a path to the goal
  NoPath,   ///< every reachable arrangement was searched: there is no path
  Memory,   ///< stopped at its memory limit; a path may still exist
  Stopped,  ///< the stop token asked it to
  /// The search filled the disk it may use, could not write a file, or
  /// could not read back the saved search it was to carry on
  /// (SlideSearch::savedUnread); see error.
  Disk,
  /// A search that keeps a window of levels (SlideSettings::window) and was
  /// asked for the meeting alone (SlideSettings::meetingOnly): its two ends
  /// met, so the goal is reached in the moves of both together, and
  /// SlideSearch::meeting says where. It has no path to give: the levels a
  /// path is traced back through were not kept, and the two halves the path
  /// is made of otherwise were not searched. Not "no path".
  Met,
};

/// One level of the search, done (SHAPELOGIC_SLIDE_TRACE in the
/// original): the line it printed.
using SlideLevelTrace = std::function<void(const std::string&)>;

/// The least free disk a slide search leaves for saving itself, besides
/// what the save writes: 100 MB.
inline constexpr std::uint64_t kSlideSaveReserve = 100000000ULL;
/// The zstd level a slide search compresses its levels' files with
/// (decision 0040): a third off the files for a few percent of the time.
inline constexpr int kSlideCompression = 9;

/// What a level search does once it has been asked to stop, for the
/// solve's progress (read on other threads while the search writes it):
/// until `saving`, it finishes what it has under way (the level being
/// merged cannot be cut short); then it writes its sets still in memory to
/// its folder, `doneBytes` of `totalBytes`, so that it can be carried on.
///
/// Before that, where a pause halted a move's expansion
/// (SLIDE-PAUSE-KEEP-WORK-PLAN, group D): while `flushing`, the search's
/// threads write what the blocks expanded reached and they still hold as
/// runs in its folder, `flushDoneBytes` of `flushTotalBytes`. Those are
/// bytes of keys as the threads hold them (SetStore::pieces), the total
/// known before the first is written and the same to the end; the files
/// come to about a third of them. An abort ends the flush, and so does a
/// drop of the move (SlideSearch::dropKept). It is over when `flushing`
/// goes off, and the save follows (`saving`). As the flush begins,
/// `totalBytes` is already what the save will write (the sets in memory,
/// each once), so that the time the whole stop takes can be told from
/// its start (D.7: the app's Saving dialog); the save sets it again as it
/// begins.
///
/// `move` is the move whose work so far the stop writes (the moves the
/// search has made, both ends together, and one), from the flush on (or
/// from the save on, where nothing was left to flush: a pause before any
/// grab of a move taken up, or after a pass of a move made in parts); 0
/// while it writes none: a stop between two moves, an abort, a pause that
/// keeps nothing (no work folder, a later pass that is not kept), a drop,
/// and from the moment the work turns out not to be kept after all (a
/// flush that cannot write its runs and leaves nothing of the move kept, a
/// save that falls back to the search without it, a sidecar that cannot be
/// written), which a Warning in the log says too.
struct SlideStopProgress {
  std::atomic<bool> saving{false};
  std::atomic<std::uint64_t> doneBytes{0};
  std::atomic<std::uint64_t> totalBytes{0};
  std::atomic<bool> flushing{false};
  std::atomic<std::uint64_t> flushDoneBytes{0};
  std::atomic<std::uint64_t> flushTotalBytes{0};
  std::atomic<std::uint64_t> move{0};

  /// Nothing told: a search of the next start begins.
  void clear() {
    saving.store(false, std::memory_order_relaxed);
    doneBytes.store(0, std::memory_order_relaxed);
    totalBytes.store(0, std::memory_order_relaxed);
    flushing.store(false, std::memory_order_relaxed);
    flushDoneBytes.store(0, std::memory_order_relaxed);
    flushTotalBytes.store(0, std::memory_order_relaxed);
    move.store(0, std::memory_order_relaxed);
  }
};


/// What the level search does between the expansions of its moves, for
/// the solve's progress (read on other threads while the search writes
/// it). `done` of `total` is arrangements for Visited and Merging, bytes
/// for Writing and Saving: a part's total is known when it begins (a merge
/// in stages counts its stages, and the total shrinks as a stage's output
/// turns out to be smaller than its input). The merge into the visited
/// sets runs beside the expansion and counts in `visitedDone` of
/// `visitedTotal` throughout; Visited is told only once it is all that is
/// left of the expansion.
struct SlidePhaseProgress {
  std::atomic<SlidePhase> phase{SlidePhase::None};
  /// The steady clock's milliseconds (slideClockMs) when the part began; 0
  /// with none.
  std::atomic<std::int64_t> since{0};
  std::atomic<std::uint64_t> done{0};
  std::atomic<std::uint64_t> total{0};
  std::atomic<std::uint64_t> visitedDone{0};
  std::atomic<std::uint64_t> visitedTotal{0};

  /// A part begun, `ofTotal` of it to do (the merges of a level add theirs
  /// to `total` as they begin).
  void begin(SlidePhase p, std::uint64_t ofTotal);
  /// The part ended: nothing to tell.
  void end();
};

/// Which half of its path a search with a window of levels is making, for
/// the solve's progress (SlideSearch::halves; read on other threads while
/// the search writes it). Where the two ends met the path is made of two
/// halves, each a search of its own (findSlidePath), which tells no depth
/// of the whole's: the whole stays as deep as where its ends met.
struct SlideHalfProgress {
  /// 0 while no half is searched; 1 for the first (from the start to the
  /// arrangement the ends met at), 2 for the second (from it to the goal).
  std::atomic<unsigned int> half{0};
  /// The half's moves (as deep as that end of the whole search was); 0 where
  /// they are not known until it is searched: a half searched on the board
  /// where the relaxed puzzle's search met, which takes that end's depth or
  /// more.
  std::atomic<unsigned int> moves{0};
  /// The moves its search has gone through so far, both of its ends.
  std::atomic<std::uint64_t> depth{0};
  /// The steady clock's milliseconds (slideClockMs) when the half began; 0
  /// with none.
  std::atomic<std::int64_t> since{0};

  /// A half begun, of `ofMoves` moves.
  void begin(unsigned int which, unsigned int ofMoves);
  /// No half under way.
  void end();
};

/// A search carried on as the relaxed puzzle's from a saved search that
/// keeps every level (docs/SLIDE-RELAXED-SWITCH-PLAN.md), for the solve's
/// progress (SlideSearch::carry; read on other threads while the search
/// writes it): while the switch writes the saved search's levels again, which
/// one and how many of them; and once the search is taken up, how deep each
/// end was when it was carried on (SlideSearch::carriedFrom).
struct SlideCarryProgress {
  /// The levels written again so far and how many there are; `levels` 0
  /// while none is written.
  std::atomic<unsigned int> written{0};
  std::atomic<unsigned int> levels{0};
  /// The level being written again: of which end (0 the start's), and
  /// which level of it.
  std::atomic<unsigned int> side{0};
  std::atomic<unsigned int> level{0};
  /// The cut of each end, the start end's first; both 0 until a search
  /// carried on so is taken up.
  std::array<std::atomic<unsigned int>, 2> from{};

  /// Level `which` of end `ofSide` being written again, `done` of `of`
  /// written before it.
  void writing(unsigned int ofSide, unsigned int which, unsigned int done, unsigned int of);
  /// No level written again any more.
  void wroteAll();
  /// Nothing told: no level written again, and no cut.
  void clear();
};

/// A level the level search makes in parts because the disk is short
/// (SlideSettings::parts 0; SlideSearch::partsTell), for the solve's
/// progress and status line, read on other threads while the search writes
/// it: which level of which end, in how many passes, the space the disk had
/// free and what making the level at once would have needed beside what
/// the search holds. A level made in parts asked for by number is not told.
struct SlidePartsProgress {
  /// The passes; 0 while no level is made in parts for the disk.
  std::atomic<unsigned int> parts{0};
  /// The end (0 the start's) and the level being made (its depth there).
  std::atomic<unsigned int> side{0};
  std::atomic<unsigned int> level{0};
  /// The free space on the search's disk as the level began, and what the
  /// level made at once would have needed there (with the reserve and what
  /// memory holds, which a save writes).
  std::atomic<std::uint64_t> freeBytes{0};
  std::atomic<std::uint64_t> needBytes{0};

  /// Level `which` of end `ofSide` begun in `passes` parts.
  void begin(unsigned int ofSide, unsigned int which, unsigned int passes, std::uint64_t free,
             std::uint64_t need);
  /// No level made in parts for the disk.
  void end();
};

/// The move the level search has under way, for the solve's progress
/// (SlideSearch::moveTell; read on other threads while the search writes
/// it): where the move stands, the level it expands and how far the pass
/// under way has got through it, which pass of how many, whether a pause now
/// would cut it short, when it and its parts began, how long its threads
/// have written what they reached, and how each end's last whole level split
/// its time between expanding, writing, merging and what followed. From
/// these slideMoveEstimate tells what a pause would lose and how long the
/// move has left. Told by the search itself, of its own moves alone: the
/// halves of a path tell nothing.
///
/// One of these outlives the runs of a search (the session's): each end's
/// split is kept while the same search is carried on from the depth it
/// stood at, so that the first move of a run is told as any other; a search
/// that begins anywhere else, or another search, starts with none.
class SlideMoveTell {
 public:
  /// What is told at one moment.
  struct State {
    /// The search is making levels: from its first word of its depth to
    /// its end. Off, no move is told.
    bool searching = false;
    /// Where the move under way stands; None with none.
    SlideMoveStage stage = SlideMoveStage::None;
    /// The moves the search has made (its two ends' levels together).
    std::uint64_t depth = 0;
    /// No move under way, and the last one made is whole (move `depth`)
    /// while the search has not gone past its end: it saves itself, writes
    /// sets, waits for its offload folder, and then looks whether to stop
    /// there (the save point, where a pause wished for the level's end is
    /// taken). False from there on (the next move is `depth` + 1), and
    /// before the first move of a run.
    bool made = false;
    /// A pause now would cut the move short, to be made again: from its
    /// start until every block of its last pass is taken and the merge into
    /// the visited sets beside it is whole, and through the pass for the
    /// goal. What SlideSearch::levelCut says of a pause heard now.
    bool cut = false;
    /// The end whose level the move expands (0 the start's), and that
    /// level's arrangements.
    unsigned int side = 0;
    std::uint64_t total = 0;
    /// The pass under way, from 1, of how many (1 of 1: made at once), and
    /// the arrangements it has expanded; of those, the ones a run before
    /// this one expanded, which a pause kept (tookUp: no work of this
    /// pass's time).
    unsigned int pass = 0;
    unsigned int passes = 0;
    std::uint64_t done = 0;
    std::uint64_t takenUp = 0;
    /// The steady clock's milliseconds (slideClockMs) when the move began
    /// (the one under way, or the last one begun since the search began to
    /// make levels: 0 before its first), when the pass began, when its last
    /// block was expanded (0 until then) and when its merges began (0 until
    /// then).
    std::int64_t began = 0;
    std::int64_t passSince = 0;
    std::int64_t expandedAt = 0;
    std::int64_t mergeSince = 0;
    /// The pass's threads writing their runs: while it expanded, the time
    /// they spent at it, over the threads (so the pass's time that was no
    /// expanding; worked out as the state is read); and since its last
    /// block was expanded, how long any of them has written.
    std::uint64_t writeMs = 0;
    std::uint64_t flushMs = 0;
    /// The merge into the visited sets beside the move is whole, or there
    /// is none.
    bool visitedWhole = true;
    /// The passes of the move done, and how long their expansions (the
    /// writing apart), their writing and their merges took together.
    unsigned int passesDone = 0;
    std::uint64_t doneExpandMs = 0;
    std::uint64_t doneWriteMs = 0;
    std::uint64_t doneMergeMs = 0;
    /// The split of each end's last whole level of this search (the start
    /// end's first; passes 0: none yet).
    std::array<SlideLevelSplit, 2> split;
    /// A pause now would keep the move's work so far beside the saved
    /// search (SLIDE-PAUSE-KEEP-WORK-PLAN, group D): the move is cut (cut)
    /// in its expansion, the visited wait or an earlier pass's merges, the
    /// search has a work folder, and the pass is one it keeps (of an end's
    /// first level after a carry, the first alone); never once a move
    /// reached the goal. Not told: a full disk or a drop at the stop.
    bool keeps = false;
    /// What the move's work so far takes, about: the passes done (their
    /// parts), the runs taken up from a pause's save and those the pass
    /// under way has written (where they are: a file's bytes, or memory);
    /// and the bytes of keys its threads hold, not written yet, which a
    /// pause's flush writes first.
    std::uint64_t keptBytes = 0;
    std::uint64_t heldBytes = 0;
    /// The move went on from what a pause kept of it (its passes done or
    /// blocks), so the time runs before this one spent on it is its work.
    bool carried = false;
  };

  /// The search `search` (its name among the saved searches) begins to
  /// make levels, `depth` moves deep; or (off) has ended. Each end's split
  /// is kept through the end, and from there on only by the same search at
  /// the depth it was last told at; everything else told is forgotten.
  void searching(bool on, std::uint64_t depth = 0, std::uint64_t search = 0);
  /// The splits are forgotten: the solve starts anew.
  void forget();
  /// A move begun: the level of `level` arrangements of end `ofSide`
  /// expanded, with a merge into the visited sets beside it or none.
  void begin(unsigned int ofSide, std::uint64_t level, bool visitedBeside);
  /// What a pause keeps of the move begun (State::keeps): `can`, it keeps
  /// the work of a pass it halts (a work folder, a stop it may hear);
  /// `laterPasses`, of every pass, not only the first (an end's first level
  /// after a carry keeps the first alone).
  void keeping(bool can, bool laterPasses);
  /// The move went on from what a pause kept of it (State::carried).
  void carriedOn();
  /// Pass `which` (from 1) of `of` begun, the passes done before it taking
  /// `doneBytes` (their parts).
  void pass(unsigned int which, unsigned int of, std::uint64_t doneBytes = 0);
  /// A thread begins to expand in the pass (on that thread).
  void joined();
  /// `n` arrangements more expanded in the pass (on the threads that
  /// expand).
  void count(std::uint64_t n) { done_.fetch_add(n, std::memory_order_relaxed); }
  /// The pass just begun goes on from what a pause kept of it: its first
  /// `n` arrangements were expanded by a run before this one. They count as
  /// done from the start (State::takenUp), and the move keeps no split for
  /// its end when it is whole: its time is not a whole level's.
  void tookUp(std::uint64_t n, std::uint64_t bytes = 0);
  /// A thread of the pass wrote a run of `bytes` (on that thread).
  void ran(std::uint64_t bytes) { runBytes_.fetch_add(bytes, std::memory_order_relaxed); }
  /// The count of the bytes of keys the pass's threads hold (State::
  /// heldBytes), which each thread's builder keeps (RunBuilder::tellHeld).
  [[nodiscard]] std::atomic<std::uint64_t>* heldCount() { return &held_; }
  /// A thread of the pass begins to write a run of what it reached, or has
  /// written it (on that thread).
  void writing(bool on);
  /// The pass's last block was taken by a thread (on that thread).
  void tookLast();
  /// Every block of the pass is expanded (on the thread that expanded the
  /// last).
  void expanded();
  /// The merge into the visited sets beside the move is whole (on its
  /// thread).
  void visitedMerged();
  /// A move reaches the goal: the expansion ends, and the pass for the goal
  /// follows, which a pause cuts (on the thread that found it).
  void hitGoal();
  /// The pass's expansion is written and its merges begin: a pause no
  /// longer cuts the last pass.
  void merging();
  /// The pass's merges are done.
  void passDone();
  /// The pass for the goal begins.
  void goal();
  /// The level is whole: the search is a move deeper, its split is kept for
  /// its end, and no move is under way (State::made until pastEnd).
  void whole();
  /// The search goes on past the end of the level made: what is told from
  /// here is the next move.
  void pastEnd();
  /// The move ended otherwise (stopped, failed): none is under way.
  void none();
  /// What is told now.
  [[nodiscard]] State snapshot() const;

 private:
  // A pause no longer cuts once the last pass's blocks are all taken and
  // the merge beside it is whole (under mutex_).
  void settle();
  // The pass's writing counted up to `now`: while the pass expands the
  // writing threads' time, after it the time any thread writes; and the
  // threads' time as time of the pass, over its threads (under mutex_).
  void accrue(std::int64_t now);
  [[nodiscard]] std::uint64_t writeShare(std::uint64_t threadMs) const;
  // A pass begins at `now`: none of its threads counted yet, nothing
  // written (under mutex_).
  void passBegins(std::int64_t now);

  mutable std::mutex mutex_;
  State state_;
  /// The search told last (searching), for the splits kept.
  std::uint64_t search_ = 0;
  /// Of the pass under way: its last block taken, the threads that expand
  /// in it, those writing a run now, the time the writing ones have spent
  /// while it expanded (their sum) and when that was last counted; of the
  /// move: a move to the goal found, and its waits for the merge into the
  /// visited sets so far.
  bool lastTaken_ = false;
  unsigned int threads_ = 0;
  unsigned int writers_ = 0;
  std::uint64_t writeThreadMs_ = 0;
  std::int64_t writeAt_ = 0;
  bool hit_ = false;
  std::uint64_t waitMs_ = 0;
  /// a pass of the move went on from what a pause kept (tookUp)
  bool tookUp_ = false;
  /// what a pause keeps of the move (keeping), and whether a move to the
  /// goal was found
  bool keepable_ = false;
  bool laterPasses_ = true;
  /// the bytes of the passes done and of the runs taken up (State::
  /// keptBytes, with runBytes_ and held_)
  std::uint64_t doneBytes_ = 0;
  std::uint64_t takenBytes_ = 0;
  std::atomic<std::uint64_t> done_{0};
  std::atomic<std::uint64_t> runBytes_{0};
  std::atomic<std::uint64_t> held_{0};
};

/// The edge count of a search with a window of kSlideEdgeWindow levels or
/// more (SlideSearch::windowEdgeRepeats; SlideSearch::windowEdgeTell), for
/// the solve's progress, read on other threads while the search writes it:
/// told as the search is taken up and after every level, the count over the
/// whole search (a search carried on counts on from its saved count).
struct SlideWindowEdgeProgress {
  /// The search's window of levels; 0 while no search with such a window
  /// has told anything.
  std::atomic<unsigned int> window{0};
  /// The one-way repeats found in the window's oldest level so far.
  std::atomic<std::uint64_t> repeats{0};

  /// The count `count` of a search with a window of `levels` levels.
  void tell(unsigned int levels, std::uint64_t count);
  /// Nothing told.
  void clear();
};

/// The folders a solve's slide searches use as its run goes on
/// (SlideSearch::folderUse; solve.searchFolders), so that the app can list
/// a running search and know which folders not to delete under it. Told on
/// the searches' threads, read on others. A folder is told when a search
/// begins to work in it, read it or may delete it: a search's own folder
/// (held while its level search lives, so that it is named before it is
/// made), the folder a switch is made in (`<into>.making`, held while the
/// switch runs), the saved search a switch or a search made by one carries
/// on from (its source), and the search's folders in offload folders
/// (decision 0050). What a run told stays told until the next run begins
/// (clear): a folder is named while it is held, or while it is there.
class SlideFolderUse {
 public:
  /// The folders told, sorted: those in the work folder, and apart those in
  /// offload folders (each named as its search's folder in the work folder).
  struct Folders {
    std::vector<std::string> work;
    std::vector<std::string> offload;
  };

  /// `dir` is used from now on: named while it is there.
  void see(const std::filesystem::path& dir, bool offload = false);
  /// `dir` is used and named, there or not, until release(dir) (as often
  /// as it was held), then while it is there.
  void hold(const std::filesystem::path& dir, bool offload = false);
  void release(const std::filesystem::path& dir);
  /// The folders named now. Looks at the disk (outside the lock).
  [[nodiscard]] Folders folders() const;
  /// Nothing told (a run begins).
  void clear();

 private:
  struct Told {
    std::filesystem::path dir;
    bool offload = false;
    unsigned int held = 0;
  };
  mutable std::mutex mutex_;
  std::vector<Told> told_;
};

/// How the level search keeps the copies of a piece in its keys
/// (SlideSearch::packing).
enum class SlidePacking : std::uint8_t {
  /// A code for each copy where that fits a key of 128 bits; else the
  /// copies of a piece as one number.
  Auto,
  /// The copies of a piece as one number wherever a piece has copies.
  Always,
  /// A code for each copy, in every key.
  Never,
};

/// When the copies to the offload folder are made, beside the levels
/// (SlideOffload::pace, a test switch).
enum class OffloadPace : std::uint8_t {
  /// On the mover's thread as soon as they are handed to it, while the
  /// search goes on: what every solve does.
  Free,
  /// The same, and between two levels the search waits for every copy
  /// handed so far: a mover faster than any level, so that a test sees
  /// levels moved however loaded the machine is.
  EachLevel,
  /// A copy begins only while the search waits for the copies, short of
  /// room on its disk: a mover slower than any level, so that a test sees
  /// that wait however loaded the machine is.
  WhenWaited,
};

/// A second folder a slide search moves its old levels to (decision 0050),
/// on another disk (a network share, say), so that the disk the search
/// works on keeps its room for the levels being made. Only what the search
/// does not read again until its path is traced back goes there: the levels
/// a search that keeps every level keeps for tracing back, once they are
/// kOffloadKeepNewest levels old and in no visited set. The levels the
/// search compares against (its newest levels, its visited sets, a window
/// of levels) stay in workDir, but for a window's older levels when
/// workDir's disk is full and whenFull asks for it (decision 0054). A file
/// is copied there whole, synced and
/// checked, then read there, and its first copy goes once no saved state
/// names it. The limits there, each 0 for none, are held together; with
/// none of maxBytes and maxPercent the files may fill the folder's disk but
/// minFree (2 GB or a twentieth of what was free at the start when 0).
struct SlideOffload {
  /// The folder (each search a folder of its own name in it, as in
  /// workDir); empty: nothing is moved.
  std::string dir;
  /// The most the search's files there may take, in bytes.
  std::uint64_t maxBytes = 0;
  /// The most they may take, in percent of the size of the folder's disk.
  double maxPercent = 0;
  /// The space the files leave free on the folder's disk, in bytes.
  std::uint64_t minFree = 0;
  /// A search with a window of levels (SlideSettings::window) moves the
  /// window's older levels there when its own disk has no room for the next
  /// level (decision 0054): each end's levels before its newest, only as
  /// many as the room lacks (and those the level after will lack, started
  /// early), read there in order from then on, which slows each level down
  /// by what reading them over the network takes. Off, such a search moves
  /// nothing and stops for the disk (SlideOutcome::Disk, saved), its
  /// SlideSearch::diskStop telling whether this would let it go on. A
  /// search that keeps every level moves its old levels whether or not.
  bool whenFull = false;
  /// A/B and test switch: the copies held to this many bytes a second, as
  /// over a slow network (0: as fast as they go).
  std::uint64_t bytesPerSecond = 0;
  /// Test switch: when the copies are made, beside the levels. The tests
  /// that look for levels moved, or for the wait between two levels, must
  /// not depend on how fast the mover's thread runs beside the search's.
  OffloadPace pace = OffloadPace::Free;
  /// A/B and test switches: the reads of the files there held to this many
  /// bytes a second, one link for every thread (0: as fast as they go), and
  /// each read waiting this many milliseconds more, a network's round trip
  /// (decision 0054): a NAS emulated on a fast disk.
  std::uint64_t readBytesPerSecond = 0;
  unsigned int readLatencyMs = 0;
  /// For the tests and benchmarks: a folder on the disk workDir is on is
  /// used too. Without it such a folder moves nothing (it would free no
  /// room there, and it is what a network share's mount point is once the
  /// share is gone: an empty folder of the computer's own disk).
  bool sameDiskOk = false;
};

/// The levels a search keeps newest of each end in workDir however old the
/// others are (SlideOffload): the newest two and those a window of levels
/// made from the saved search (windowFromSaved) takes, and a margin. (The
/// wall of a search carried on as the relaxed puzzle's reaches a level or
/// two further back: those are read where they are, in the offload folder.)
inline constexpr unsigned int kOffloadKeepNewest = 4;

/// What a slide search and a sliding solve's options both hold: the
/// search's settings that the options pass on as they are. Both derive from
/// it, so slideSearchFor copies it whole and a new switch cannot be left
/// out of the copy (cleanup item 11.8). The program sets memoryBytes,
/// workDir and diskBudget (the CLI from SHAPELOGIC_SLIDE_DIR or the user's
/// cache folder, the engine from its settings).
struct SlideSettings {
  /// With SlideSearch::maxMemoryStates 0, budget half the physical memory, not 2 GB.
  bool highMemory = false;
  /// With SlideSearch::maxMemoryStates 0, the memory the arrangements may
  /// fill, in bytes; 0 for the budget highMemory says (memoryBudget). Set, highMemory
  /// plays no part.
  std::uint64_t memoryBytes = 0;
  /// Let a piece carry what is nested in its outline.
  bool nested = false;
  /// Let a piece also carry what is partly nested in its outline: a piece
  /// with at least one cell in the outline, the rest sticking out of it.
  /// A further move: the moves that leave such pieces behind stay. Implies
  /// nested.
  bool partialNested = false;
  /// On a tray more than one layer deep, let a piece also move up and
  /// down; off, every piece stays in its layer.
  bool verticalMoves = false;
  /// Where the level search keeps its levels once they outgrow the memory
  /// budget, in a folder of its own that goes when the search ends unless
  /// the search is saved there (SlideSearch::resume). Empty: everything stays in
  /// memory, and the budget is the limit.
  std::string workDir;
  /// Disk those levels may take, in bytes; 0 for half the free space, at
  /// most 200 GB. Either way it is held to what the disk has room for
  /// (diskBudgetFor in base/system.h). Without nested slides the levels
  /// kept for tracing the path back are thinned (every other one goes)
  /// once they take half of it, or leave too little of it or of the disk
  /// for the next level to be made in, so mostly the newest levels count
  /// against it.
  std::uint64_t diskBudget = 0;
  /// The most those levels may take in percent of the size of workDir's
  /// disk (0: none): held together with diskBudget, the smaller counting
  /// (decision 0050).
  double diskPercent = 0;
  /// The space the search leaves free on workDir's disk, in bytes (0: only
  /// the reserve it always leaves, SlideSearch::diskReserve): it stops,
  /// saved, before the free space would fall below it (decision 0050).
  std::uint64_t diskMinFree = 0;
  /// Where the old levels go (decision 0050); its dir empty for nowhere.
  SlideOffload offload;
  /// A/B switch: the zstd level the files of the levels are compressed
  /// with as the merge writes them, every thread a part (1 to 19). What is
  /// read once and deleted (the runs a level is made from) and what one
  /// thread writes while the search waits (a level leaving memory, a save,
  /// the merged visited sets of nested slides) always gets the fastest. 0
  /// writes every file as it is. A saved search is carried on whatever it
  /// was written with.
  int compression = kSlideCompression;
  /// For the tests, a disk that fills: the write that takes the search's
  /// files past this many bytes fails, and every write after it; with
  /// failWriteOnce only that one (the disk has room again once the files
  /// of the level being made are gone). 0 for none.
  std::uint64_t failWriteAt = 0;
  bool failWriteOnce = false;
  /// For the tests, never set by an option, a small disk: the space free on
  /// the disk is taken to be this many bytes less what the search's files
  /// take (and no more than the disk has), wherever the level search asks
  /// for it; and the room Free Disk and Continue checks for a switch made
  /// from a saved search (freeDisk: switchCarryRoom), a disk that holds the
  /// work folder's files. A setting, not a field of SlideSearch alone, so that a solve's
  /// runs (SolveSession) can be given one. 0: the disk's own.
  std::uint64_t pretendDiskBytes = 0;
  /// A/B switch: a new search goes from the start alone. (A saved search
  /// that has a goal end is carried on with it.)
  bool oneEnd = false;
  /// A/B switches: the original search over text keys (the fallback for
  /// trays the position tables cannot pack into the widest key, 512 bits;
  /// it finds a path as short, on one thread, with no levels on disk);
  /// like pieces told apart instead of searched as one.
  bool legacy = false;
  bool likePiecesApart = false;
  /// A/B switch: how the copies of a piece are kept in a key. The level
  /// search's key holds a code for each piece, in 64 bits or in 128; a
  /// board that needs more keeps the copies of each piece as one number
  /// (which of the piece's places they hold, not a place each: four copies
  /// with 64 places each take 20 bits, not 24), and then goes to wider
  /// keys, of 192, 256 and 512 bits. The same search either way, level for
  /// level. Loose stops (SlideSearch::grid) are never kept so.
  SlidePacking packing = SlidePacking::Auto;
  /// A/B switch: the narrowest key the level search tries, in bits (64,
  /// 128, 192, 256 or 512); 0 for the narrowest there is.
  unsigned int minKeyBits = 0;
  /// A/B switch: with a grid, every stop of a grid cell told apart instead
  /// of searched as one.
  bool gridStopsApart = false;
  /// A/B switch: with a grid, an arrangement numbers every position of a
  /// piece, as it does without one, instead of only the positions the grid
  /// lets it stop at. The same search in more bits: a board that fits a
  /// key of 128 bits only with the stops numbered takes a wider one.
  bool plainKeys = false;
  /// For test runs that must end at the same depth each time: the level
  /// search stops before a level that would take it past this many moves,
  /// both ends counted, as a save point stops it (the level under way
  /// finishes, the search is saved where it has a folder, the outcome is
  /// Stopped). Carried on with a larger limit, or none, it goes on. 0 for
  /// none. The search over text keys runs to its end, as it does without it.
  unsigned int maxDepth = 0;
  /// A window of levels (0: off, every level is kept): a search from both
  /// ends keeps, at each end, only its newest `window` levels (the one being
  /// expanded and those before it; at least kSlideMinWindow, the two every
  /// level is made from), each a set of its own, and deletes a level as it
  /// leaves the window. The moves that cannot be made backwards (nested
  /// slides) are looked for in those levels alone, so no visited sets are
  /// kept, and no levels for tracing the path back: where the two ends meet
  /// the search has the arrangement they met at and the moves to it from
  /// each end, not a path. The path is then made of two halves, from the
  /// start to that arrangement and from it to the goal, each a far smaller
  /// search of its own that keeps its levels, of the board's own puzzle
  /// without ranked keys or the relaxed puzzle (findSlidePath), or with
  /// meetingOnly the search ends there (SlideOutcome::Met). A one-way move
  /// whose arrangement was reached more than `window` - 1 levels before the
  /// level expanded is not seen to be a repeat: the arrangement is searched
  /// again (more arrangements, never another number of moves). The watch is
  /// SlideSearch::windowEdgeRepeats, which tells something only of a window
  /// of 4 or more: see there.
  /// Only a search that can go from both ends from its first level has a
  /// window (the goal one arrangement; with nested slides the moves made
  /// backwards); any other search, the search over text keys and a search
  /// with oneEnd run as they do without it. Without nested slides nothing
  /// is looked for beyond the newest two levels, which are all it keeps.
  unsigned int window = 0;
  /// A/B and test switch: a search with a window of levels ends where its
  /// two ends meet (SlideOutcome::Met, SlideSearch::meeting), and the path's
  /// two halves are not searched. Its saved search goes as it ends.
  bool meetingOnly = false;
  /// With a window of levels and `resume`: where this start has no saved
  /// search with the window but one that keeps every level (a search from
  /// both ends with nested slides, saved as any is), the search with the
  /// window is made from it and carried on from its depth: a folder of its
  /// own name gets the newest `window` levels of each end, as hard links to
  /// the saved search's files where the volume has them (no disk taken),
  /// else as copies, and the state that names them. The saved search that
  /// keeps every level is left as it was through the switch, and deleted by
  /// the search made from it once that no longer needs it (keepSaved says
  /// when, and keeps it).
  /// A start with neither saved search, or whose saved search is not such a
  /// search, is refused: nothing is searched, and the outcome is Disk with
  /// SlideSearch::fromSavedRefused and why in error. Where the search with
  /// the window is saved already, that is carried on. No part of a
  /// search's name: it says where a search begins, not which it is.
  /// With ranked, a saved search that keeps every level and is not ranked
  /// is taken too: the window's levels are written again in ranked keys (a
  /// copy, never a link), and the saved search is left as it was by that.
  /// With relaxed, on a board that has the relaxed puzzle, the board's own
  /// saved search (every level kept, every stop told apart, saved without
  /// ranked keys or the relaxed puzzle) is carried on as the relaxed
  /// puzzle's search (docs/SLIDE-RELAXED-SWITCH-PLAN.md): each end's newest
  /// levels are written again in the relaxed puzzle's keys, the window's
  /// and below them the wall the first level made after is looked up in
  /// (wallExtra), under the relaxed search's own name, which is carried on
  /// from then on as any; its state tells where each end was carried on
  /// from. The same saved search in ranked keys (ranked, or rankedDefault's)
  /// is carried on so too, and first where both are saved: each level read
  /// once in order and written, no runs and no sort (CellModel::relaxedOf),
  /// in room for the levels as they are. That switch comes before the
  /// ranked one, and where it is
  /// refused or stopped the run ends: the saved search is never made into
  /// both. Two ends that hold an arrangement in common as they are carried
  /// on have met there, at their depths (Met, before any level is made).
  /// Else the first level made at each end is looked up, every arrangement
  /// of it, in the levels taken along (SlideSearch::wallRepeats tells what
  /// was found where), after which the wall's files go and the search is a
  /// search with a window as any other; where the moves of its two ends
  /// meet, they are no fewer than the relaxed puzzle's fewest and no more
  /// than the board's. A search with a window made from a saved one before
  /// the relaxed switch was built (named without the relaxed puzzle) is
  /// carried on as it is.
  bool windowFromSaved = false;
  /// Ranked keys (docs/SLIDE-EFFICIENCY-PLAN.md, stage 6): a board made of
  /// the cells of its grid (optimized paths), with blocks that fill whole
  /// cells and small pieces that sit inside one cell each, keys an
  /// arrangement by its number among those its cell model can have, a
  /// 64-bit key however many bits a code for each piece would take (63 for
  /// "1 to 8 Heart" against 100): half the memory an arrangement takes in a
  /// 128-bit key, and smaller level files. The same search, level for
  /// level. Any other board, and a search with loose stops (from the start
  /// alone), runs in the keys it has without it (the log says why). Part of
  /// a search's name whenever it is asked for, used or not, so a search
  /// with it never takes up one without it, nor the reverse (but see
  /// rankedDefault, whose search in ranked keys has the same name); but no
  /// part of the name of the relaxed puzzle's search (see relaxed), whose
  /// keys are the relaxed ranks either way.
  bool ranked = false;
  /// The relaxed puzzle (docs/SLIDE-EFFICIENCY-PLAN.md, stage 7), for a
  /// board with a cell model (see ranked) searched from both ends with
  /// nested slides: a small piece alone in a cell of the grid, with no
  /// block there, counts as anywhere in that cell, whatever stop it reached
  /// or was left at. An arrangement is then where the blocks are and which
  /// cell each small piece is in (a ranked 64-bit key without the stops:
  /// 61 bits for "1 to 8 Heart"), and stands for the arrangements with each
  /// such piece at each of its stops; a move is a move of any of them. About
  /// a third fewer arrangements a level than with every stop told apart.
  /// The fewest moves it finds are those of the relaxed puzzle: never more
  /// than the board's, and fewer where a path needs a piece moved between
  /// two stops of an empty cell (a block left it at one and another block
  /// takes it at another). The relaxed puzzle's path is then replayed on
  /// the board, each small piece kept at its real stop and a move added
  /// wherever the next needs it at another (SlideSearch::relaxedMoves and
  /// addedMoves): the path given is the board's, every step a move, of the
  /// relaxed fewest moves and those added, and it has the fewest moves when
  /// none were added; else the fewest are at most that many fewer. With a
  /// window of levels the meeting is the relaxed puzzle's, and its halves
  /// are searched on the board: their path, the fewest moves through that
  /// arrangement, is given where it has the relaxed puzzle's moves (then
  /// it has the fewest), else the relaxed puzzle's halves are searched too
  /// and the shorter of their replayed path and the board's is given. Any
  /// other board or search runs as without it (unrelaxedWhy says why): no
  /// cell model, stops in a cell that are not one move apart, a block
  /// whose outline takes in a cell it does not fill where a small piece
  /// stops, a goal of more than one arrangement, moves that cannot be made
  /// backwards, a search with oneEnd. The keys are ranked whether or not
  /// `ranked` is set, and the relaxed puzzle's search has one name with it
  /// and without. Part of a search's name whenever it is asked for (and
  /// oneEnd is not), used or not.
  bool relaxed = false;
  /// Levels made in parts (docs/SLIDE-EFFICIENCY-PLAN.md, stage 9): how many
  /// passes the level search makes each level in. 1: one, every level made
  /// at once. Above 1 (at most kSlideMaxParts): each pass expands the whole
  /// newest level again and keeps only the arrangements whose key lies in
  /// its range of the keys (the ranges cut where a sample of the newest
  /// level says they hold about as many arrangements each), so a pass's
  /// runs, which are most of the disk the making of a level takes (decision
  /// 0040), are about that share of what they are at once; the passes go in
  /// key order, so their parts join into the level without a merge. The
  /// same levels, level for level, and the same path; the moves of a level
  /// are worked out once a pass, so a level takes about as many times as
  /// long to expand. 0, the default for every search (docs/PLAN_FINISHED/
  /// SLIDE-SWITCH-PLAN.md, stage 1): as the disk needs, each level in the
  /// fewest passes (at most kSlideAutoParts) whose measured need fits the
  /// space free on the disk, one while it has room, so a search with room
  /// makes the same run as with 1; the search stops for the disk (Disk) only
  /// when the most passes do not fit. The need of a search that keeps every
  /// level counts the merge of its visited sets beside the level, which
  /// passes do not divide. A level the disk splits is told
  /// (SlideSearch::partsTell). No part of a search's name: a saved search is
  /// carried on with any number of parts.
  unsigned int parts = 0;
  /// With windowFromSaved, where the relaxed puzzle's search is made from
  /// the board's own saved search (see there): the levels each end takes
  /// past those the first level made after can come back to (the model's
  /// empty cells and three: wallLevelsFor, docs/SLIDE-RELAXED-SWITCH-PLAN.md,
  /// C2). 1, the default, is the guard: one level more, in which nothing may
  /// be found. No part of a search's name: it says how much of the saved
  /// search is taken along, not which search is made.
  /// When an end's first level is made, it is looked up in the levels it
  /// can come back to and this many more, as far as the end holds them (a
  /// search made with more looks in no more than this run asks, one made
  /// with fewer in what it has). Where that is more than it can come back
  /// to, and not the end's every level, the oldest level looked in is the
  /// guard: an arrangement of the first level found there and in no newer
  /// level says that older levels, not taken along, may hold more, which
  /// would be searched again. The search then ends before the level is kept
  /// (Disk, SlideSearch::fromSavedRefused, the carried-on search deleted,
  /// the saved search it was made from as it was), and says to carry on
  /// with one level more.
  unsigned int wallExtra = 1;
  /// For the tests, never set by an option: where a search carried on as
  /// the relaxed puzzle's makes the first level of an end (windowFromSaved,
  /// wallExtra), the levels that level can come back to are taken to be
  /// this many (the newest two at least), not the model's empty cells and
  /// three. With 2 and wallExtra 0 the level is looked up as any other
  /// level is, and takes for new what the wall would have found; with one
  /// fewer than the model's and wallExtra 1 the guard is a level the first
  /// level may come back to. 0: off. No part of a search's name.
  unsigned int thinWall = 0;
  /// With windowFromSaved: the saved search that keeps every level which a
  /// search with a window of levels is made from is kept, for the tests and
  /// comparisons (the app has no such choice). Without it the search made
  /// deletes it by itself, with its folders in offload folders, once it no
  /// longer needs it (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 6b; what
  /// became of it is told in SlideSearch::freed): at the first save after
  /// which each of its ends has made a level since the switch (of one
  /// carried on as the relaxed puzzle's: its first level, looked up in the
  /// wall with the guard at nothing, the wall gone), and only once that
  /// save is whole on the disk; or, where its two ends meet before that,
  /// once the path through their meeting is joined and taken (a path that
  /// breaks the search's bound is refused with the saved search still
  /// there), or before that for a half of the path that stops for the
  /// disk, which then goes on with the disk it took. Until then a refusal,
  /// a guard that ends the search, a stop or an abort finds the saved
  /// search as it was. The search's state names it meanwhile, with what it
  /// stood at, and only a folder that still holds exactly that saved search
  /// is deleted (the same problem and name, every level kept, no meeting,
  /// as deep and with as much visited): anything else is kept and told. A
  /// search taken up whose state says the deletion is still to do (the
  /// program was killed between the save and the deletion) does it then, by
  /// the same checks, before its next level. Never begun once a stop has
  /// been asked for, but at the path's end. With this set nothing is
  /// deleted, the search made records no saved search to delete, and one
  /// taken up that has one recorded forgets it; but for a saved search cut
  /// for the switch (freeDisk), which is not kept: there is nothing in it
  /// to go back to, so the search made from it records it, keeps it
  /// recorded, and deletes it, as without this. No part of a search's name:
  /// it says what becomes of another search, not which this one is.
  bool keepSaved = false;
  /// With windowFromSaved: Free Disk and Continue (docs/PLAN_FINISHED/
  /// SLIDE-SWITCH-PLAN.md, item 2), the switch at a full search's disk stop.
  /// Where the disk has room for the switch beside the saved search that
  /// keeps every level (what the switch writes, and the first level the
  /// search made goes on to make: switchRoomFor), it is the switch as
  /// without this. Where it has not, the switch first frees what it never
  /// reads: the saved search's visited sets, and every level file below
  /// those it takes, in its folder and in its offload folders. In this
  /// order, so that a crash, a stop or a full disk at any point leaves one
  /// search that a run with windowFromSaved carries on: (1) checked, nothing
  /// changed: the state, every level it takes, the room with what is freed
  /// (refused with nothing changed where even that is too little); (2) the
  /// saved search's state rewritten as the cut state (BTSLSV10: it names
  /// only the levels kept, and says it was cut; detail::SavedSearch::
  /// cutForSwitch), written and synced before anything is deleted; (3) the
  /// files it no longer names deleted; (4) the switch, from that state.
  /// From then on there is no way back: a cut search is carried on only by a
  /// switch (any run with windowFromSaved takes it up, with this set or not,
  /// at (3) or (4)); a search that keeps every level refuses it, and Abort
  /// throws it away. The levels kept stay until the search made has made a
  /// level at each end, then go with the rest of it, as after any switch.
  /// The relaxed puzzle's switch refused from a cut search (its guard found
  /// an arrangement, or the cut kept too few levels for its wall) frees
  /// nothing more: the search is carried on as the board's own, the ranked
  /// or linked window from the levels kept (SlideSearch::boardWindowWhy).
  /// Plays no part with keepSaved, which deletes nothing of a saved search
  /// not cut (one cut by an earlier run is carried on, and deleted, as
  /// above whatever the two say). No part of a search's name: it says what
  /// becomes of another search, not which this one is.
  bool freeDisk = false;
  /// With windowFromSaved and relaxed: the later relaxed switch (docs/
  /// PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 2 and stage 5), from a paused
  /// search that keeps only its newest moves. Where the relaxed puzzle's
  /// search is not saved, the board's own search of the start with the same
  /// window, named without the relaxed puzzle (what windowFromSaved carries
  /// on as it is without this), is carried on as the relaxed puzzle's, and
  /// before a saved search that keeps every level (that one is less deep:
  /// the window was made from it, or begun beside it): each end's window
  /// levels written again in the relaxed puzzle's keys (from ranked keys in
  /// one pass, relaxedLevel; from the keys of before sorted again, as
  /// decision 0053's switch does, which for a window's few levels takes far
  /// less than the search it saves), its cut each end's depth, and no wall
  /// below them: the first level made at each end is looked up in the
  /// window's levels alone, every arrangement of it, with no guard where
  /// the window is no more than the levels that level can come back to (the
  /// window of 3 always is). The argument asks for the empty cells and three
  /// (C2), which a window of 3 is not, so the switch is made only where the
  /// data says the window's levels are enough: on a board of at most
  /// kSlideRelaxedFromWindowCells empty cells; on one of more it is refused
  /// with why, nothing changed (Abort, and solve as the relaxed puzzle from
  /// the first move, is the way). A wall too thin is slow, never wrong
  /// (decision 0053): the moves at the meeting are no fewer than the relaxed
  /// puzzle's fewest and no more than the board's. A search with the window
  /// whose ends have met is refused (its path is what is left to make).
  /// The state is BTSLSV08 with the cuts, and the search made deletes the
  /// one it was made from once each end has made a level (keepSaved), as
  /// after any switch. No part of a search's name: it says where a search
  /// begins.
  bool relaxedFromWindow = false;
  /// A saved search carried on drops the work a pause kept of the move it
  /// cut short (its half-built move: partial.bin, then the runs and parts
  /// it names that the state does not) as it is taken up, and makes that
  /// move again from its first pass, as where that work does not fit
  /// (CLI --slide-drop-half-built; the app drops it with
  /// sliding.dropHalfBuilt before Continue). Made again in more passes, the
  /// move may have the room where going on from the kept work has not
  /// (SlideHalfBuiltFit::dropMakesRoom). Done by the run that holds the
  /// problem's lock, and a run killed after it makes the move again. No
  /// part of a search's name: it says what becomes of a move's work, not
  /// which search this is.
  bool dropHalfBuilt = false;
  /// Ranked keys where they fit, and only there (decision 0053's follow-up;
  /// what a solve's searches with nested slides on a grid get without
  /// Efficiency mode: slideSettingsFor): a new search that goes from both
  /// ends on a board with a cell model keys its arrangements by their rank,
  /// as with `ranked`, and is then the ranked search by name too (a search
  /// with `ranked` on that board carries it on, and it one of theirs). Every
  /// other search, a board with no cell model, one searched from the start
  /// alone (oneEnd, loose stops, a goal of more than one arrangement, moves
  /// that cannot be made backwards), runs, and is named, exactly as without
  /// it: nothing of this is part of such a search's name, where `ranked`
  /// asked for and not used is. A search saved for the start is found
  /// before a new one is begun, in ranked keys or in those a search had
  /// without this (one saved by an earlier version, or with
  /// SlidingOptions::packedKeys), and carried on in the keys it has. With
  /// windowFromSaved, a window of the board's own keys is made from a saved
  /// search without ranked keys by links, in that search's keys (only
  /// `ranked` itself has its levels written again in ranked keys). The
  /// halves of a path (findSlidePath) that are searched with every level
  /// kept run without it, as they did. No part of a search's name by
  /// itself: the name follows the keys the search runs in (searchKeyOf).
  bool rankedDefault = false;
  /// For the tests, never set by an option of the app or the CLI (the
  /// engine sets it from SHAPELOGIC_TEST_SLIDE_FLUSH_MS, for the app's e2e
  /// tests of the Saving dialog): the least time a pause's flush takes, in
  /// milliseconds. The flush waits so long before it writes, looking for an
  /// abort and a drop of the move (SlideSearch::dropKept) every 10 ms, as
  /// its writes do every 64 K keys; 0 waits for nothing.
  std::uint32_t flushPaceMs = 0;
  /// For the tests, never set by an option of the app or the CLI (the
  /// engine sets it from SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING, for the app's
  /// e2e tests of the Pause question, which need a move whose work a pause
  /// throws away): a pause keeps nothing of the move it cuts short, as no
  /// work folder would (no blocks of the pass it halts, no passes done), and
  /// the move is told as lost whole (SlideMoveNow::keeps false).
  bool keepNothing = false;
};

/// The most passes a level is made in when asked for by number
/// (SlideSettings::parts), and when the disk decides (parts 0): beyond that
/// each further pass costs a whole expansion more and saves little, since
/// what is left is the level itself.
inline constexpr unsigned int kSlideMaxParts = 64;
inline constexpr unsigned int kSlideAutoParts = 8;

/// The most levels SlideSettings::wallExtra takes past the wall's own.
inline constexpr unsigned int kSlideMaxWallExtra = 16;

/// The least window of levels (SlideSettings::window): the level being
/// expanded and the one before it, which every level is made from.
inline constexpr unsigned int kSlideMinWindow = 2;

/// The window of levels of Efficiency mode (SlidingOptions::efficiency):
/// every one-way repeat measured on "1 to 8 Heart" came exactly two levels
/// back, which a window of three holds (docs/SLIDE-EFFICIENCY-PLAN.md).
inline constexpr unsigned int kSlideEfficiencyWindow = 3;

/// The window of levels of Free Disk and Continue from a full search (no
/// optimized paths) with nested slides from both ends (docs/PLAN_FINISHED/
/// SLIDE-SWITCH-PLAN.md, answer 4): one level more than Efficiency mode's,
/// so that the oldest is the window's edge and its count
/// (SlideSearch::windowEdgeRepeats) watches the window's safety as the
/// search goes. Measured 0 at every level of every fixture tried
/// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 8 item 8).
inline constexpr unsigned int kSlideFullWindow = 4;

/// The least window whose oldest level is its edge: one of several levels
/// looked in for a one-way move's repeat, so that its count tells
/// something (SlideSearch::windowEdgeRepeats).
inline constexpr unsigned int kSlideEdgeWindow = 4;

/// The most empty cells (CellModel::emptyCells) of a board whose search
/// with a window of levels is carried on as the relaxed puzzle's
/// (SlideSettings::relaxedFromWindow; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md,
/// answer 2): on boards of 1 or 2 no first level made after the relaxed
/// switch came back to a level older than the window's 3 (the oracle's
/// 1,773 generated boards and about 1,000 more, 6 Heart at 15 pairs of
/// cuts, Board 1 switched at 140 moves); on boards of 3 or more with a
/// block of more than one cell a move may take three to undo, and some
/// first levels did.
inline constexpr unsigned int kSlideRelaxedFromWindowCells = 2;

/// Where the two ends of a search that keeps a window of levels met.
struct SlideMeeting {
  /// The arrangement both ends reached: each piece's placement, in the
  /// assembly's order, as the states of a path give them. Which copy of a
  /// piece sits where is not told (the search keeps copies as one).
  State board{0};
  /// The moves from the start to it, and from it to the goal: together the
  /// fewest moves from the start to the goal (of a search carried on, see
  /// carriedFrom: no more than the board's fewest).
  unsigned int fromStart = 0;
  unsigned int fromGoal = 0;
  /// The search was the relaxed puzzle's (SlideSettings::relaxed): the moves
  /// are the relaxed puzzle's, which are no more than the board's fewest (a
  /// path of the board may take more: SlideSearch::addedMoves, once the
  /// path is made), and the board is told as a relaxed arrangement, a small
  /// piece alone in a cell at the first of its stops there.
  bool relaxed = false;
  /// Of a search carried on as the relaxed puzzle's from a saved search that
  /// keeps every level and tells every stop apart (SlideSettings::
  /// windowFromSaved; docs/SLIDE-RELAXED-SWITCH-PLAN.md, C4): how deep the
  /// start end and the goal end were when it was carried on (an end carried
  /// on before its first move tells 0); both 0 for any other search. Then
  /// the moves at the meeting, H = fromStart + fromGoal, are no fewer than
  /// the relaxed puzzle's fewest and no more than the board's: a path of the
  /// board of H moves has the fewest, and the relaxed puzzle's halves may
  /// have fewer than their ends' depths (joinHalves).
  std::array<unsigned int, 2> carriedFrom{};
  /// For each piece the first of the pieces the search kept as one with it
  /// (its copies; itself for a piece that has none): the board stands for
  /// every arrangement that swaps such pieces.
  std::vector<unsigned int> alike;
  /// The folder the meeting is saved in (the search's own, which then holds
  /// its state and no level), where what of the path is made is kept as it
  /// is made; empty when the search saves nothing (no workDir,
  /// meetingOnly) or the meeting could not be written.
  std::string saved;
  /// Where the meeting could not be written: the search's folder, when it
  /// still holds the search as it was last saved while it ran (decision
  /// 0040: a failed save never costs the last good one). A search carried
  /// on takes that save up, meets again and saves the meeting then; the
  /// folder goes once the path is whole. Empty otherwise.
  std::string lastSave;
};

/// One level that the first level made at an end of a search carried on as
/// the relaxed puzzle's was looked up in (SlideWallRepeats::levels).
struct SlideWallLevel {
  /// The level: so many moves from the end's start (or before its goal).
  unsigned int level = 0;
  /// The arrangements of the first level's moves found in this level and in
  /// no newer one: those a move that can be made backwards reached, and
  /// those a one-way move reached (an arrangement that both kinds reached
  /// is counted in each).
  std::uint64_t twoWay = 0;
  std::uint64_t oneWay = 0;
  /// Those found in this level, whether a newer of the levels looked in
  /// holds them too or not, counted the same way (never an arrangement of
  /// the end's newest two levels: those are taken out before the lookup).
  std::uint64_t inLevel = 0;
};

/// What the first level made at one end of a search carried on as the
/// relaxed puzzle's (SlideSettings::windowFromSaved) found again in the
/// levels taken along from the saved search (SlideSearch::wallRepeats).
struct SlideWallRepeats {
  /// The end: false the start's, true the goal's; and the depth it was
  /// carried on from (its cut).
  bool goalEnd = false;
  unsigned int cut = 0;
  /// The levels below the end's newest two that every arrangement of the
  /// level was looked up in, the newest first (the cut - 2, then older);
  /// none where the end is only two levels deep.
  std::vector<SlideWallLevel> levels;
  /// Whether the oldest of them was the guard (SlideSettings::wallExtra):
  /// its twoWay and oneWay are then 0, or the search ended there.
  bool guard = false;
};

/// A step of Free Disk and Continue's cut (SlideSettings::freeDisk), as
/// SlideSearch::onCutStep tells it.
enum class SlideCutStep : std::uint8_t {
  /// The state, the levels and the room checked: nothing changed yet.
  Checked,
  /// The cut state written and synced in the saved search's folder: nothing
  /// deleted yet.
  Written,
  /// A file the cut state does not name is about to be deleted (told before
  /// each one).
  Deleting,
  /// Every such file deleted: the switch comes next.
  Deleted,
};

/// What became of the saved search that keeps every level which a search
/// with a window of levels was made from, once the search made no longer
/// needed it (SlideSettings::keepSaved; SlideSearch::freed).
struct SlideFreed {
  /// Its folder in the work folder.
  std::string folder;
  /// Deleted, all of it, with its folders in offload folders, and the bytes
  /// that freed on the disk (a file the search made holds a link to frees
  /// nothing): all its files took as the deletion was begun, in this run
  /// or, where the program was killed in the deletion, the one before.
  bool deleted = false;
  std::uint64_t bytes = 0;
  /// Deleted but for files that could not be (`why`): no saved search any
  /// more, `bytes` what is freed so far; the search tries again and tells
  /// again once they are gone. `deleted` is false until then.
  bool left = false;
  /// Neither: why nothing was deleted. What is in the folder is not that
  /// saved search as it was, and is kept as it is; or its state could not
  /// be read or renamed just now, and the search tries again. With
  /// `deleted`: its levels in an offload folder that could not be found,
  /// which stay there. Empty otherwise.
  std::string why;
  /// The window of levels that saved search kept, for the later relaxed
  /// switch's (SlideSettings::relaxedFromWindow); 0 where it kept every
  /// level.
  unsigned int window = 0;
};

/// What Free Disk and Continue (SlideSettings::freeDisk; docs/PLAN_FINISHED/
/// SLIDE-SWITCH-PLAN.md, items 2 and 3) would do with a saved search that
/// keeps every level, by the switch's own room check (detail::switchRoomFor,
/// the sums freeDiskFirst makes before it cuts), nothing written: told at
/// the disk stop of such a search (SlideDiskStop) and for Continue
/// (SlideCarryPlan, sliding.resumeAdvice).
struct SlideFreeDisk {
  /// The switch has room: beside the saved search, or once what the switch
  /// never reads of it is deleted. False: refused with nothing deleted.
  bool helps = false;
  /// The saved search is cut first, its files the switch never reads
  /// deleted (no room beside it), or was cut by an earlier run: there is no
  /// way back to it as it was. False: nothing of it is deleted before the
  /// switch.
  bool cuts = false;
  /// What the cut deletes on the search's disk: the saved search's visited
  /// sets and its levels below those the switch takes (detail::WindowPlan::
  /// cutBytes; their copies in an offload folder are not counted).
  std::uint64_t freesBytes = 0;
  /// What the switch needs on that disk: what it writes (nothing where it
  /// links the levels) and the first level the search made then makes.
  std::uint64_t needBytes = 0;
  /// The room it has for that: beside the saved search, or with `cuts` once
  /// the cut has freed its bytes. `helps` is needBytes <= roomBytes.
  std::uint64_t roomBytes = 0;
  /// The window of levels the search made by the switch keeps
  /// (SlideSettings::window): at a disk stop kSlideEfficiencyWindow for a
  /// search on a grid, kSlideFullWindow for a full search (freeDiskWindow).
  unsigned int window = 0;
};

/// The disk of a move a pause cut short (its half-built move: the passes
/// and blocks the pause kept beside the state, kPartsFile;
/// SLIDE-PAUSE-KEEP-WORK-PLAN, D.6) as a search carried on takes it up,
/// before the move goes on (LevelSearch::resume): what halfBuiltFit
/// reckons its room from, as it was then.
struct SlideHalfBuiltRoom {
  /// The files the kept work takes on the search's disk.
  std::uint64_t keptBytes = 0;
  /// The search's files there, the kept ones among them, and of those its
  /// own (no links to another search's files): what the disk the search
  /// may take counts as free space it may take again (diskBudgetFor).
  std::uint64_t usedBytes = 0;
  std::uint64_t ownBytes = 0;
  /// What memory holds, which a save writes, and the free space the
  /// search leaves on its disk (its reserve, or SlideSettings::diskMinFree).
  std::uint64_t memoryBytes = 0;
  std::uint64_t reserveBytes = 0;
  /// The passes the move goes on in, and what the rest of it may take
  /// beyond the kept files (what the whole move takes in those passes, as
  /// the disk check between two levels reckons it, less what is kept).
  unsigned int passes = 1;
  std::uint64_t restBytes = 0;
  /// The move made again from its first pass, the kept work dropped: in
  /// the most passes it may be made in (the parts asked for, else
  /// kSlideAutoParts), and what it takes then.
  unsigned int anewPasses = 1;
  std::uint64_t anewBytes = 0;
};

/// Whether a half-built move has its room (halfBuiltFit).
struct SlideHalfBuiltFit {
  /// The move goes on from the kept work.
  bool fits = true;
  /// Held by the disk the search may take: its levels take more than that
  /// without the kept work (a smaller budget since the pause), which
  /// dropping the kept work does not change. Else held by the free space.
  bool byLimit = false;
  /// Not `fits`, but the move made again from its first pass, the kept
  /// work dropped, has the room (in more passes than the move was cut in:
  /// in as many it needs the same room).
  bool dropMakesRoom = false;
  /// As SlideDiskStop has them: the room the rest of the move needs (with
  /// the free space, the reserve and what memory holds besides), and the
  /// room there is (0 when byLimit).
  std::uint64_t needBytes = 0;
  std::uint64_t freeBytes = 0;
};

/// The room of a half-built move whose figures are `room` where the search
/// may take `budget` bytes of its disk and the disk has `free` bytes free
/// (none: not known, and nothing held by it): as the disk checks between
/// two levels have it, at that point of the move (the levels over the
/// budget without the kept work, or less free than the reserve, memory
/// and the rest of the move need).
[[nodiscard]] SlideHalfBuiltFit halfBuiltFit(const SlideHalfBuiltRoom& room, std::uint64_t budget,
                                             std::optional<std::uint64_t> free);

/// A disk stop before a half-built move went on (SlideDiskStop::halfBuilt):
/// the saved search's folder, the move (the two ends' depths and one), and
/// its room as it was then.
struct SlideHalfBuiltStop {
  std::string folder;
  std::uint64_t move = 0;
  SlideHalfBuiltRoom room;
  SlideHalfBuiltFit fit;
};

/// Why a level search stopped for the disk before a level (SlideOutcome::
/// Disk, saved), told so that the offload folder can be offered (decision
/// 0054): what the next level needs, the room there was, and what moving
/// levels to the offload folder would give; and, for a search that keeps
/// every level, what Free Disk and Continue would do (freeDiskOffers).
struct SlideDiskStop {
  /// The room the next level needs on the search's disk: what making it
  /// takes (in the parts it would be made in) and, held by the free space,
  /// the reserve and what memory holds.
  std::uint64_t needBytes = 0;
  /// The room there was for it: the free space, or (byLimit) what the disk
  /// the search may take left (0 when the search took more).
  std::uint64_t freeBytes = 0;
  /// Held by the disk the search may take (diskBudget, diskPercent), not by
  /// the free space.
  bool byLimit = false;
  /// What the offload folder could take off the search's disk now: a
  /// window's levels before each end's newest, or the levels a search that
  /// keeps every level keeps for tracing back, kOffloadKeepNewest old and in
  /// no visited set, not moved yet.
  std::uint64_t movableBytes = 0;
  /// Whether the offload folder would let the search go on: moving those
  /// gives the next level its room (in the most parts it may take), and the
  /// search did not use the folder (none was set, or a window search
  /// without SlideOffload::whenFull) nor found it unusable.
  bool offloadHelps = false;
  /// Free Disk and Continue that keeps the search's puzzle: the switch to
  /// the same puzzle's search with a window of levels (freeDiskWindow:
  /// kSlideEfficiencyWindow on a grid, kSlideFullWindow for a full search;
  /// in the keys the search asks for: the window linked to its files, or in
  /// ranked keys where those are asked for by name and it has none), with
  /// freeDisk. None where it cannot be made: a search with a window
  /// already, one without nested slides or both ends, a saved search the
  /// switch would refuse (detail::planWindow).
  std::optional<SlideFreeDisk> freeDisk;
  /// Free Disk and Continue as the relaxed puzzle: the switch Efficiency
  /// mode makes with windowFromSaved and freeDisk (SlideCarryOn::Relaxed).
  /// None where the board has no relaxed puzzle, where the search is of the
  /// relaxed puzzle already, or where it cannot be made.
  std::optional<SlideFreeDisk> freeDiskRelaxed;
  /// A stop as a saved search was carried on, before the move a pause cut
  /// short went on from what it kept (D.6): that move's room. The folder
  /// is left as it was found, the kept work with it, for the next Continue
  /// (or the work dropped first: dropHalfBuilt). needBytes and freeBytes
  /// are its fit's. None for a stop between two levels.
  std::optional<SlideHalfBuiltStop> halfBuilt;
};

/// For the tests, never set by the app or the CLI: the point inside the
/// expansion of a move at which the level search stops itself as a pause
/// would (SlideSearch::stopAtGrab).
struct SlideGrabStop {
  /// Off unless set.
  bool on = false;
  /// The move, by the depth it starts from: both ends' depths together, as
  /// SlideSearch::onDepth tells it as the move before ends.
  std::uint64_t move = 0;
  /// The end whose level the move expands: 0 the start's, 1 the goal's, -1
  /// either.
  int end = -1;
  /// The pass of a level made in parts, from 0 (0 for a level made at once).
  unsigned int pass = 0;
  /// The grabs of the pass's blocks (kBlocksPerGrab blocks each) taken
  /// before the stop: 0 stops the pass before its first block. A pass with
  /// no more grabs than this is not stopped. Of a pass that goes on from
  /// what a pause kept: the grabs this run takes, from the block the pass
  /// goes on in (0 stops it before it expands anything more).
  std::size_t grabs = 0;
};

/// Of a pause that halted a move's expansion: the blocks of the pass under
/// way whose work the level search handed to its stop's save
/// (SlideSearch::blocksKept; SLIDE-PAUSE-KEEP-WORK-PLAN, group D). The
/// level's blocks before `blocks` were each expanded whole and once, none
/// from it on was touched, and the runs hold what they reached, all of it.
struct SlideBlocksKept {
  /// The end whose level the move expands (0 the start's, 1 the goal's),
  /// and that end's depth: the level expanded is its newest.
  int end = 0;
  unsigned int depth = 0;
  /// The pass halted, from 0, of how many (0 of 1: a level made at once).
  unsigned int pass = 0;
  unsigned int passes = 1;
  /// The watermark: the blocks done, of how many the level had, as it was
  /// cut into blocks while it was expanded; and the arrangements of the
  /// blocks done.
  std::uint64_t blocks = 0;
  std::uint64_t ofBlocks = 0;
  std::uint64_t keys = 0;
  /// The first arrangement of the level not expanded, as the 64-bit words
  /// of its key, the least significant first (as many as the key has);
  /// empty where every block is done. The level's arrangements before it
  /// are the `keys` expanded, whatever blocks the level is cut into: a
  /// save that writes the level from memory to its file cuts them anew, so
  /// what is left of the level is told by this arrangement, never by the
  /// blocks' number.
  std::vector<std::uint64_t> next;
  /// The runs of what the blocks done reached by moves that can be made
  /// backwards and by those that cannot, and the arrangements in each
  /// kind's runs together (one reached from several threads is in several).
  std::size_t runs = 0;
  std::size_t oneWayRuns = 0;
  std::uint64_t runKeys = 0;
  std::uint64_t oneWayKeys = 0;
  /// The runs' files, each kind's, and what they take on the disk.
  std::vector<std::string> runFiles;
  std::vector<std::string> oneWayFiles;
  std::uint64_t fileBytes = 0;
  /// The halt's flush: the bytes of keys the threads still held, which it
  /// wrote as the last runs, and how long that took.
  std::uint64_t flushBytes = 0;
  std::uint64_t flushMs = 0;
  /// Whether the stop's save named them in the sidecar beside its state
  /// (partial.bin), their runs left in the search's folder. Not yet while
  /// onBlocksKept is told (the sidecar is written after); never where no
  /// arrangement was expanded and no pass was done (nothing to keep), or
  /// where the sidecar could not be written (the runs go then).
  bool saved = false;
};

/// For the tests: a step of a pause's save that holds work of the level it
/// cut short (SlideSearch::onKeptSave; SLIDE-PAUSE-KEEP-WORK-PLAN, D.3), in
/// the order of its writes: the files, the state, the sidecar.
enum class SlideKeptStep : std::uint8_t {
  /// The halt's flush is over and the save has written nothing yet: the
  /// folder holds the state of before, if any.
  Flushed,
  /// Every set of the search is a file; the state is written next.
  Filed,
  /// The state is written; the sidecar that names what is kept is next.
  StateWritten,
  /// The sidecar is written (not told where there was nothing to keep, or
  /// it could not be written).
  Written,
  /// The state could not be written with the kept work beside it: the
  /// kept work goes next, and the state is written without it (D.6).
  Unsaved,
};

/// For the tests: a step of a search carried on that goes on from what a
/// pause kept of the level it cut short (SlideSearch::onKeptTakeUp;
/// SLIDE-PAUSE-KEEP-WORK-PLAN, D.4), in order. The sidecar and every file
/// it names stay on the disk as the pause left them through the first two,
/// so a run killed there leaves the same work to take up again.
enum class SlideTakeUpStep : std::uint8_t {
  /// The saved search is taken up, what was kept with it; nothing of the
  /// level is expanded yet.
  TakenUp,
  /// The pass the level goes on with is expanded to its end (or the step
  /// ended in it: the goal, a failure); the sidecar goes next, then the
  /// pass's merges take the runs kept.
  Expanded,
  /// The sidecar is gone, no file it named yet: a run killed from here on
  /// leaves those for leftovers, and makes the move again.
  Forgotten,
};

/// For the tests (SlideSearch::proveBlocksKept): what the level search
/// found when it checked the blocks a pause kept against the level
/// expanded again.
struct SlideBlocksProof {
  /// What was kept was checked against the level's arrangements before
  /// the first one not expanded, expanded again one after the other on one
  /// thread (the whole blocks before the watermark, and of the block that
  /// arrangement lies in, where a pass taken up inside a block was halted
  /// again, those before it): the runs hold exactly what those reach, by
  /// each kind of move, their arrangements are the count kept, and none of
  /// them reaches the goal.
  bool checked = false;
  /// And the runs kept with the rest of the level expanded afresh, from
  /// the first arrangement not expanded on, came to what the whole pass
  /// expanded at once comes to: of the level as it is, and of a copy of it
  /// cut into other blocks (as a save cuts a level it writes from memory),
  /// in which that arrangement lies inside a block. Off where what is left
  /// reaches the goal (a search from the start alone, in its last move):
  /// that pass ends there, with no runs to compare.
  bool wholeChecked = false;
  /// What differed; empty when nothing did.
  std::string wrong;
};

/// The settings of one slide search, and how it went.
struct SlideSearch : SlideSettings {
  /// Arrangements' worth of memory the search may fill (memoryStates each)
  /// before its sets go to files, or with no work folder before it gives
  /// up; 0 for the memory budget.
  std::uint64_t maxMemoryStates = 0;
  /// When set (and maxMemoryStates is 0), the memory budget is this search's share
  /// of what the searches running at once share, read again as the search
  /// goes, so it shrinks when another search starts and grows when one
  /// ends; memoryBytes and highMemory play no part. The caller holds a
  /// lease on it for as long as the search runs.
  const MemoryShare* memoryShare = nullptr;
  /// Polled as the search runs; a stop request ends it (Stopped). The
  /// level search saves itself as it stops (see resume), unless the stop
  /// is an abort, which throws the search away.
  StopToken stop;
  /// A save point: polled by the level search between two levels only, so
  /// a request lets the level under way finish and then ends the search
  /// (Stopped) saved as a stop saves it, with no level cut short. A search
  /// carried on after it has lost nothing, and every run that stops here is
  /// at least a level further than it began: saving a long search over and
  /// over can never hold it at one level, however long a level takes. Not
  /// polled with nowhere to save (no workDir), nor by the search over text
  /// keys: those run to their end, as they do without it.
  StopToken savePoint;
  /// When set, the level search tells what it does once stopped.
  SlideStopProgress* stopProgress = nullptr;
  /// Polled once the search is stopped for a pause: a request has the pause
  /// keep nothing of the move under way (D.7: the app's Drop This Move and
  /// Quit Now). Asked before the pause, or while its flush runs, the flush
  /// writes nothing more and what it wrote goes; asked while the stop's
  /// save runs, the save writes the search at its last whole move and no
  /// sidecar (the work kept of the move, a pass of a move made in parts and
  /// the runs a run before this one kept with it, go with their files);
  /// asked once the sidecar is written, it changes nothing. The search is
  /// saved either way, as a pause before group D saved it, and the move is
  /// made again at Continue. Never reset (decision 0004): the session makes
  /// one source a run (SolveSession::dropMove).
  StopToken dropKept;
  /// When set, the arrangements the search visits are added to it as it
  /// goes, so that it can count a whole solve's searches: a search carried
  /// on adds only those it visits now (its saved count is in `visited`),
  /// and a level cut short by a stop takes its own back off.
  std::atomic<std::uint64_t>* progress = nullptr;
  /// When set, the level search keeps it up to date with the moves it has
  /// searched to (both ends together).
  std::atomic<std::uint64_t>* depthProgress = nullptr;
  /// When set, tells while the level search takes up its saved search (its
  /// state read, its level files opened, the visited sets read back) and
  /// searches no move yet, which a deep search does for seconds: the
  /// steady clock's milliseconds (slideClockMs) when that began, 0 while
  /// it does not. The level that waited to go into the visited sets is no
  /// part of it: that merge, minutes deep in a search, runs beside the
  /// first move and is told as the move's (SlideMoveTell, SlidePhaseProgress).
  /// Longer only for a search an earlier version saved (its files written
  /// again, levels its visited sets lack put there first) and while a
  /// switch writes a saved search's levels again.
  std::atomic<std::int64_t>* pickingUpSince = nullptr;
  /// When set, the level search tells here which part of a move it is in
  /// when it is not expanding one, and how far that part has got.
  SlidePhaseProgress* phase = nullptr;
  /// When set, a search with a window of levels tells here which half of
  /// its path it is making once its two ends have met, and how deep that
  /// half's search is (findSlidePath). A half of a half tells nothing more.
  SlideHalfProgress* halves = nullptr;
  /// When set, a search carried on as the relaxed puzzle's tells here the
  /// levels its switch writes again, and its cuts once it is taken up. A
  /// half of its path tells nothing.
  SlideCarryProgress* carry = nullptr;
  /// When set, the level search tells here the level it is making in parts
  /// because the disk is short (parts 0), while it makes it; a half of its
  /// path tells its own.
  SlidePartsProgress* partsTell = nullptr;
  /// When set, the level search tells here the move it has under way: how
  /// far it is, whether a pause would cut it, and each end's last level's
  /// split of its time (SlideMoveTell). A half of its path tells nothing.
  SlideMoveTell* moveTell = nullptr;
  /// When set, a search with a window of kSlideEdgeWindow levels or more
  /// tells here its edge count (windowEdgeRepeats) as it is taken up and
  /// after every level; any other search, and a half of its path, tells
  /// nothing.
  SlideWindowEdgeProgress* windowEdgeTell = nullptr;
  /// When set, the search tells here the folders it works in, reads or may
  /// delete (SlideFolderUse); the halves of its path tell theirs too.
  SlideFolderUse* folderUse = nullptr;
  /// When set, counts the levels searched out while the path is traced back
  /// across thinned levels.
  std::atomic<std::uint64_t>* traced = nullptr;
  /// When set, the search puts a picture of an arrangement it is looking
  /// at here when one is asked for (a live preview).
  SearchSample* sample = nullptr;
  /// The threads the level search spreads its levels over; null for a pool
  /// of the search's own of `threads` threads.
  ThreadPool* pool = nullptr;
  /// Threads for the level search: at most this many of the pool's; 0 for
  /// all of the pool's, or with no pool, every hardware thread.
  unsigned int threads = 0;
  /// Free disk the search leaves so that it can always save itself: it
  /// stops (Disk, saved) before the free space falls below this plus what
  /// a save writes (its sets in memory) and what making the next level may
  /// take: the level's size times what the levels before it took at their
  /// most, runs and all, for each byte they came to (decision 0040).
  /// The tests raise it to make a disk look full.
  std::uint64_t diskReserve = kSlideSaveReserve;
  /// The smallest level, in bytes on the disk, whose making is measured
  /// for what the next will take (the files of a smaller one are mostly
  /// their indexes). The tests lower it for their small puzzles.
  std::uint64_t measureLevelBytes = 1000000;
  /// Bytes the search's sets may take in memory before they go to files;
  /// 0 for the memory budget. A small search never touches the disk.
  std::uint64_t memoryLevelBytes = 0;
  /// Carry on this start's saved search in workDir, if there is one (a
  /// search stopped by its token is saved there, and so is one that filled
  /// its disk budget or the disk, or could not write a file: that one from
  /// its last whole level, or failing that as it was last saved while it
  /// ran). One saved by a version before 1.10, whose files were not
  /// compressed, is carried on too, its files written again as this version
  /// writes them (decision 0041). A saved search that cannot be read back
  /// is left as it is and nothing is searched (savedUnread). Off, a saved
  /// search is thrown away.
  bool resume = true;
  /// SlidingOptions::packedKeys took away ranked keys where they would fit
  /// (slideSearchFor sets it where slideSettingsFor would otherwise have set
  /// SlideSettings::rankedDefault). findSlidePath then says in the log, at
  /// LogLevel::Info, when the start has a search saved in ranked keys, which
  /// such a search leaves alone and does not carry on.
  bool packedKeysAsked = false;
  /// Save the search as it runs, so that a crash loses little: a minute
  /// in, then as often as saving stays cheap (SaveCadence). Off, it is
  /// saved only when it stops. autosaveFloorSeconds is the least time
  /// between two saves (the tests ask for less).
  bool autosave = true;
  unsigned int autosaveFloorSeconds = 60;
  /// For the tests: save after every level however long saving takes
  /// (SaveCadence's wait off), so the saves, and what they write, do not
  /// hang on how fast the machine and its disk are.
  bool autosaveEveryLevel = false;
  /// A save asked for the end of the level under way, beside the autosave
  /// and whenever that would next come (SolveSession::saveSoon: a puzzle
  /// file was saved while the search ran, and names the search as of its
  /// last whole level): the level search, where it saves itself as it runs
  /// (`autosave`, with a work folder), takes the request at the next
  /// level's end and saves its state there, so that the folder holds the
  /// search at least as far as the file says. Never a stop: the search goes
  /// on, and no token is touched (decision 0004). Polled where the save
  /// point is; any save of the state at a level's end answers it. Null for
  /// none. The halves of a path share it (each saves in its own folder).
  std::atomic<bool>* saveSoon = nullptr;
  /// Search from the goal as well once a level has this many arrangements,
  /// when the goal is one arrangement: the ends meet in the middle, and the
  /// path is as short. 0 for the default, a million; smaller puzzles find
  /// the same path as a search from the start alone.
  ///
  /// With nested slides the default is the first level, and the goal end
  /// makes the moves backwards (decision 0033). It does so only with whole
  /// nesting (not partialNested), with every stop told apart, and while no
  /// piece could hold more than a few others; otherwise the search goes
  /// from the start alone. With a grid the search from both ends is taken
  /// before the loose stops, which only a search from the start can use.
  std::uint64_t meetFrom = 0;
  /// Keep every this-many-th level for tracing the path back from the
  /// start (1: every level; the search thins them further as the disk
  /// fills). Above 1 the gaps are searched when the path is traced: the
  /// tests set it to try that on small puzzles. Not with nested slides.
  unsigned int keepEvery = 1;

  /// Optimized paths: with a size above 1, a piece may stop only where its
  /// place, x and y modulo the size, is one of its grid offsets: an offset
  /// at which a piece of the same cells starts or fills a goal, or lies
  /// wholly in the outline of another piece at one of that piece's offsets
  /// (a block's hole). A piece with no such offset stops anywhere. Pieces
  /// still pass through the cells between. The search is a restriction: a
  /// path it finds is real but may have more than the fewest moves, and
  /// NoPath proves nothing. 0 or 1 searches every stop.
  ///
  /// With nested slides the stops a piece has inside one cell of the grid
  /// are searched as one where the piece can be at any of them (loose
  /// stops, decision 0031): the same moves found, in fewer arrangements.
  /// Only a search from the start alone has them (see meetFrom).
  int grid = 0;
  /// Told each level the level search finishes; empty for none.
  SlideLevelTrace onLevel;
  /// The level search's lines for the application's log, on the search's
  /// thread: a saved search carried on (how deep each end is), one that
  /// could not be and why (it is searched afresh), and a stop short of the
  /// end (the disk budget reached, saved or not); and, at LogLevel::Debug
  /// for a debug log, each level done (both ends' depths, the disk against
  /// its budget and the space free), the levels thinned out, each save and
  /// the files it names, and what a saved search's state names when it is
  /// read back. Empty for none.
  std::function<void(LogLevel, const std::string&)> onLog;
  /// Told, on the search's thread, what became of the saved search this
  /// one was made from as it is deleted or kept (SlideSettings::keepSaved;
  /// `freed` holds the same once the search has ended): for a progress
  /// display, the search going on for long after. Empty for none.
  std::function<void(const SlideFreed&)> onFreed;
  /// The level search: told how many moves deep it is (both ends
  /// together) as it begins (a search carried on: the depth it goes on
  /// from, whose moves the caller may not have times for) and each time it is a move deeper, on the search's thread, so
  /// that the caller can time each move (the Performance Analysis). Empty
  /// for none.
  std::function<void(std::uint64_t)> onDepth;
  /// The level search: told each time a level of this run is whole, where
  /// the search can stop at a save point (with a work folder; never told
  /// without one), on the search's thread, right before it looks at
  /// `savePoint`: whoever holds that token's source may ask for it here,
  /// and the search then stops at this level's end. So a stop at the end of
  /// the level under way can be kept as a wish that is taken back until the
  /// level ends, with no token reset (decision 0004): the solve session's
  /// pause at the level end (SolveSession::pauseAtLevelEnd). The halves of a
  /// path keep it: each is a search of its own, with level ends of its own.
  /// Not told at a level's end where the search ends by itself (the goal
  /// found, nothing left, the ends met, the disk full). Empty for none.
  std::function<void()> onLevelEnd;
  /// For the tests: a search taken up puts the level that waited to go
  /// into its visited sets there before it searches anything, one merge
  /// after another on one thread, as every version up to 2.3 did, instead
  /// of beside its first move (LevelSearch::restoreVisited). The tests
  /// compare the visited sets the two ways come to.
  bool takeUpSerially = false;
  /// The level search, with nested slides: told the arrangements a merge
  /// into the visited sets has taken so far, at each one, on the thread
  /// that merges, before that merge looks at `stop` (which it then does at
  /// every arrangement, not now and then). For the tests, which stop a
  /// search in the middle of such a merge with it. Empty for none.
  std::function<void(std::uint64_t)> onVisitedMerge;
  /// The level search: told as a thread of a level's expansion has
  /// expanded a grab of the level's blocks (a few at a time), before it
  /// looks at `stop` for its next grab, with the block after the grab's
  /// last and how many the level has (the two equal at the grab that takes
  /// the last block), on the threads that expand, several at once. For the
  /// tests, which stop a search inside a move's expansion with it, and as
  /// its last block is taken. Empty for none.
  std::function<void(std::size_t, std::size_t)> onGrab;
  /// For the tests, never set by an option: the level search stops itself
  /// inside the expansion of the move this names, once so many grabs of the
  /// pass's blocks are taken, as a pause asked there would: a Pause asked of
  /// a stop source the run makes from `stop` (decision 0009), whose token
  /// `stop` is from then on, so that everything that hears a pause (the
  /// merge into the visited sets beside the move, the stop's save, the
  /// halves of a path) hears it. Exactly the grabs before the stop are taken
  /// and expanded, whatever the thread count: the grabs are handed out one
  /// at a time against the limit, none past it. Not fixed by it is how far
  /// the merge into the visited sets beside the move had got, which runs on
  /// a thread of its own and hears the pause as it would a user's. Spent
  /// once it stops a search (`on` goes off), so that the same settings carry
  /// the search on; a half of a path (findSlidePath) never has it.
  SlideGrabStop stopAtGrab;
  /// Out, for the tests: the blocks of the pass that stopAtGrab let be taken
  /// before it stopped the search (its grabs times kBlocksPerGrab: never
  /// the pass's last; of a pass that goes on from what a pause kept, the
  /// blocks this run took, from the one it went on in); empty when it did
  /// not stop it.
  std::optional<std::uint64_t> grabStopped;
  /// For the tests: the level search checks the blocks a pause keeps of the
  /// pass it halted (blocksKept) as it halts, before anything is saved or
  /// dropped: the level's blocks before the watermark expanded again on one
  /// thread, the rest expanded afresh from the watermark as a search
  /// carried on will, and the whole pass at once, none of them counted or
  /// told; blocksProof says what it found. The pause is not heard by it;
  /// an abort ends it.
  bool proveBlocksKept = false;
  /// Out, for the tests: what proveBlocksKept found; empty when nothing
  /// was checked (no pause kept blocks, or it was off).
  std::optional<SlideBlocksProof> blocksProof;
  /// For the tests: told by the stop's save, on the search's thread, what
  /// it holds of the pass a pause halted (blocksKept), once every run is a
  /// file and the state is written, before the sidecar names them. Empty
  /// for none.
  std::function<void(const SlideBlocksKept&)> onBlocksKept;
  /// For the tests: told at each step of a pause's save that holds work of
  /// the level it cut short (passes done, blocks done), on the search's
  /// thread: the tests copy the search's folder there, which is what a run
  /// killed at that moment leaves. Empty for none.
  std::function<void(SlideKeptStep)> onKeptSave;
  /// For the tests: told at each step of a search carried on that goes on
  /// from what a pause kept (a sidecar taken up), on the search's thread,
  /// for the same copies. Empty for none.
  std::function<void(SlideTakeUpStep)> onKeptTakeUp;
  /// For the tests: told as the search of one half of a split search is set
  /// up (findSlidePath), with the half's settings, which it may change, and
  /// whether that search keeps a window of levels (a half searched on the
  /// board that outgrew its room; the relaxed puzzle's halves have the
  /// relaxed option on). The tests give a half
  /// that keeps every level a budget of its own, to see one that outgrows
  /// it searched with a window and split again. Empty for none.
  std::function<void(SlideSearch&, bool)> onHalf;
  /// For the tests: windowFromSaved copies the saved search's levels where
  /// it would link them, as on a volume without hard links.
  bool copySavedLevels = false;
  /// For the tests: told as each pass of a level made in parts begins
  /// (SlideSettings::parts), on the search's thread, with the pass (from 0)
  /// and how many the level has; not told of a level made at once. The
  /// tests stop a search in a later pass with it. Empty for none.
  std::function<void(unsigned int, unsigned int)> onPart;
  /// For the tests: told at each step of Free Disk and Continue's cut
  /// (SlideSettings::freeDisk), on the search's thread, before the stop is
  /// looked at again: the tests copy the work folder there (what a run
  /// killed at that moment leaves), ask for a stop, or make a folder that
  /// cannot be written. Empty for none.
  std::function<void(SlideCutStep)> onCutStep;

  /// Out: how the search ended, and how many arrangements it visited.
  SlideOutcome outcome = SlideOutcome::NoPath;
  std::uint64_t visited = 0;
  /// Out: the memory limit the search used, in arrangements.
  std::uint64_t memoryStates = 0;
  /// Out, for the level search: the moves searched to (both ends together),
  /// and the most disk its levels took.
  std::uint64_t depth = 0;
  std::uint64_t diskBytes = 0;
  /// Out, for the level search: how many levels apart the levels kept for
  /// tracing the path back are (1: every level).
  unsigned int levelInterval = 1;
  /// Out, for the level search: it carried on a saved search; it was saved
  /// when it stopped (a search with `resume` carries it on). A pause that
  /// came while a saved search was still being taken up leaves that search
  /// as it was saved: `saved` then, and not `resumed` (nothing was searched,
  /// nothing written).
  bool resumed = false;
  bool saved = false;
  /// Out, for the level search: it is saved as it stood when it stopped
  /// (the save made as it stopped was written), so that a search carried
  /// on from it makes nothing again but a level the stop cut short
  /// (levelCut). Off, though `saved`, where that save could not be written
  /// and the search is left as it was last saved while it ran, a level or
  /// more behind; where a stop found it still taking a saved search up; and
  /// of a search whose two ends had met, where the half under way is not
  /// saved so (the meeting is kept, and the half searched again).
  bool savedAsStopped = false;
  /// Out, for the level search: a stop cut short the level it was making
  /// (in its expansion, in the merge into the visited sets beside it, or
  /// while the goal's first move was looked for): what was done of the
  /// level is thrown away, and it is made again from its start when the
  /// search is carried on (but for the passes a pause kept of a level made
  /// in parts: partsKept). Off for a stop that cut nothing: between two
  /// levels (a save point; a pause heard in a level's last merge, which
  /// finishes the level first) and while a saved search was taken up. Of a
  /// search whose two ends had met: whether the search of the half under
  /// way was cut so.
  bool levelCut = false;
  /// Out, for the level search: there is a saved search of this start that
  /// could not be carried on (a file that could not be read, or is not
  /// whole, or the state names a search this one is not). Nothing was
  /// searched and the saved search stays as it is, to be tried again or
  /// thrown away (resume off); the outcome is Disk and error says why.
  bool savedUnread = false;
  /// Out, for the level search: the files of a saved search of an earlier
  /// version that were written again as this version writes them, and
  /// those that could not be (they are read as they are).
  unsigned int convertedFiles = 0;
  unsigned int unconvertedFiles = 0;
  /// Out, for the level search: the most disk the making of a level took,
  /// besides what the search held before, for each byte the level came to
  /// (0 when no level went to the disk).
  double levelWorkRatio = 0;
  /// Out, for the level search: the most passes a level of this run was
  /// made in (SlideSettings::parts): 1 when every level was made at once,
  /// 0 when no level was made.
  unsigned int levelParts = 0;
  /// Out, for the level search: of a level made in parts that a pause cut
  /// short in a later pass, the passes done that its save kept beside the
  /// state (kPartsFile), which a search carried on goes on from; 0 when
  /// none was kept (the level is made again from its first pass; the
  /// blocks done of that pass may be kept all the same: blocksKept).
  unsigned int partsKept = 0;
  /// Out, for the level search: of a saved search carried on, the passes
  /// done it took up of the level a pause cut short (partsKept), the level
  /// going on with the next; 0 when it took up none.
  unsigned int partsTakenUp = 0;
  /// Out, for the level search: of a saved search carried on, the blocks of
  /// the expansion a pause cut short that it took up instead of expanding
  /// them again (SLIDE-PAUSE-KEEP-WORK-PLAN, group D), as the pause counted
  /// them (SlideBlocksKept::blocks: the level may be cut into other blocks
  /// by now); 0 when it took up none. Set as the level goes on: a sidecar
  /// read and never gone on from (a stop before the move, the other end's
  /// move first) leaves it 0.
  std::uint64_t blocksTakenUp = 0;
  /// Out, for the level search: with blocksTakenUp, the arrangements those
  /// blocks held (SlideBlocksKept::keys: the level's arrangements before
  /// the first one not expanded), which the pass did not expand again; and
  /// the arrangements the pass expanded itself after them in this run.
  /// Where the pass came to its end the two are the level's arrangements,
  /// each expanded once.
  std::uint64_t keysTakenUp = 0;
  std::uint64_t takenUpRest = 0;
  /// Out, for the level search: of a pause that halted a move's expansion,
  /// the blocks done of the pass under way that its save was handed, their
  /// work written as runs in the search's folder beside the state
  /// (SLIDE-PAUSE-KEEP-WORK-PLAN, group D); empty where none was: a stop
  /// that is no pause, one outside an expansion, a search with no folder, a
  /// later pass of an end's first level after a carry, a flush an abort
  /// ended or that could not be written, a save that fits only without
  /// them. The save names them in the sidecar beside the state
  /// (kPartsFile; SlideBlocksKept::saved says whether it did) and leaves
  /// the runs in the folder: the search carried on reads and checks the
  /// sidecar and goes on from them (blocksTakenUp), or drops them where
  /// they do not fit and makes the pass again. Of a pass taken up and
  /// halted again: everything before the arrangement it goes on from next,
  /// what was taken up with what this run expanded after it; of a sidecar
  /// taken up that a stop came before the level went on, what it held.
  std::optional<SlideBlocksKept> blocksKept;
  /// Out, for the tests: what the level search's store said of a failed
  /// write, or of a set it could not make, as the search ended (Memory or
  /// Disk; NoPath for none). A pause's flush that cannot write a run takes
  /// its failure back and loses only what it was to keep, so a search
  /// paused and saved after one ends with none.
  SlideOutcome storeFailure = SlideOutcome::NoPath;
  /// Out, for the level search: the stops inside a grid cell were searched
  /// as one (see grid). Then `visited` counts arrangements that may each
  /// stand for several.
  bool looseStops = false;
  /// Out, for the level search: the bits of the key it ran in (64, 128,
  /// 192, 256 or 512; 0 when the search over text keys ran), how many of
  /// them the arrangements take, and whether the copies of a piece were
  /// kept as one number (see packing).
  unsigned int keyWidth = 0;
  unsigned int keyBits = 0;
  bool packedKeys = false;
  /// Out, for the level search: the keys were ranked (SlideSettings::ranked,
  /// or rankedDefault where they fit); and, asked for either way and not
  /// used, why not (the board has no cell model, the search has loose stops
  /// or, of rankedDefault, goes from the start alone), else empty.
  bool rankedKeys = false;
  std::string unrankedWhy;
  /// Out, for the level search: it searched the relaxed puzzle
  /// (SlideSettings::relaxed): `visited` counts relaxed arrangements, and
  /// the moves found are the relaxed puzzle's, its path replayed on the
  /// board (see there). And, asked for and not so, why not, else empty.
  bool relaxedSearch = false;
  std::string unrelaxedWhy;
  /// Out, for a search of the relaxed puzzle that found its path: the
  /// relaxed puzzle's fewest moves (D), and how many more the path
  /// findSlidePath gives has (r): every step of it a move of the board, D +
  /// r moves (the relaxed puzzle's path replayed, a move added where a small
  /// piece must change stops first, or, with a window of levels, the halves
  /// searched on the board where that is shorter). The board's fewest moves
  /// (on the grid's stops) are between D and D + r: with r 0 the path has
  /// the fewest. 0 otherwise.
  ///
  /// Of a search carried on as the relaxed puzzle's (carriedFrom), the first
  /// is H, the moves at its meeting: a lower bound of the board's fewest and
  /// no fewer than the relaxed puzzle's own fewest, which it is not said to
  /// be (docs/SLIDE-RELAXED-SWITCH-PLAN.md, C4). The board's fewest are
  /// still between it and it + r, and r 0 still says the path has the
  /// fewest. Where the path such a search found broke that bound and the
  /// saved search it was made from was no longer there to go back to, the
  /// path is given all the same, with a warning in the log and no bound:
  /// the first is 0 then (never so otherwise: H is 1 at least), and r the
  /// path's moves.
  unsigned int relaxedMoves = 0;
  unsigned int addedMoves = 0;
  /// Out, for a search with a window of levels carried on as the relaxed
  /// puzzle's from a saved search that keeps every level and tells every
  /// stop apart (windowFromSaved; docs/SLIDE-RELAXED-SWITCH-PLAN.md): how
  /// deep the start end and the goal end were when it was carried on, as
  /// its state says (SlideMeeting::carriedFrom), and the arrangements that
  /// saved search had visited by then, every stop told apart, which
  /// `visited` counts beside the relaxed arrangements visited after. Told
  /// once the level search has taken such a search up (its guard may still
  /// end it: fromSavedRefused); both cuts 0 and no count for any other
  /// search, and for a run that never took it up (the switch refused or
  /// stopped before the search was made).
  std::array<unsigned int, 2> carriedFrom{};
  std::uint64_t carriedVisited = 0;
  /// Out, for the level search with nested slides: arrangements reached by a
  /// move that cannot be made backwards that had been reached two or more
  /// moves earlier, so had to be looked for on disk.
  std::uint64_t oneWayRepeats = 0;
  /// Out, for a search with a window of levels and nested slides: the
  /// one-way repeats (oneWayRepeats) found in the oldest level of a full
  /// window, over the whole search. It is a watch only with a window of 4
  /// or more, where the oldest level is one of several looked in: 0 there
  /// says no repeat found reached as far back as the window's edge, so a
  /// window one level smaller sees every repeat this one sees (repeats
  /// older than any window looks in are never seen: 0 is a sign, not a
  /// proof); above 0, repeats reach the edge, and older ones may be going
  /// unseen. With a window of 3 the oldest level is
  /// the only one looked in, so the count is oneWayRepeats itself whatever
  /// the window misses, and says nothing; a window of 2 looks in none (0).
  std::uint64_t windowEdgeRepeats = 0;
  /// Out, for a search with a window of levels whose two ends met: where.
  /// With Met that is all there is; with Found the path was made of the two
  /// halves that join there.
  std::optional<SlideMeeting> meeting;
  /// Out, with windowFromSaved: the folder of the saved search that keeps
  /// every level which the search with a window of levels was made from in
  /// this run (left as it was by that; `freed` tells when the search made
  /// deleted it); empty when none was.
  std::string convertedFrom;
  /// Out, with convertedFrom: the window of levels that saved search kept
  /// (SlideSettings::relaxedFromWindow), 0 where it kept every level.
  unsigned int convertedWindow = 0;
  /// Out, of a search with a window of levels made from a saved search that
  /// keeps every level (windowFromSaved, in this run or an earlier one):
  /// what became of that saved search in this run, once this search no
  /// longer needed it (SlideSettings::keepSaved): deleted, with the bytes
  /// freed, or kept, with why. None while it is still needed (through the
  /// halves of a path whose ends met before each had made a level), with
  /// keepSaved, where nothing was there any more, and for any other search.
  std::optional<SlideFreed> freed;
  /// Out, with windowFromSaved: the search was refused (see there), and
  /// nothing was searched or changed; error says why. Also of a search
  /// carried on as the relaxed puzzle's that found an arrangement of an
  /// end's first level in its guard level (SlideSettings::wallExtra): the
  /// carried-on search is deleted, the saved search it was made from is as
  /// it was. And of a switch whose saved search was cut for it
  /// (SlideSettings::freeDisk; `cutFrom`), refused or ended by a deletion
  /// that left too little room after the cut: the saved search stays cut,
  /// for a later run to carry on.
  bool fromSavedRefused = false;
  /// Out, with windowFromSaved: the folder of the saved search that keeps
  /// every level which the switch of this run cut for it (SlideSettings::
  /// freeDisk), or found cut by an earlier run and took up; and the bytes on
  /// the work folder's disk the deletion of what the cut state does not name
  /// freed in this run (files with no other name; those of an offload
  /// folder on that disk too). Empty and 0 for any other run, and where the
  /// switch had room beside the saved search.
  std::string cutFrom;
  std::uint64_t cutFreedBytes = 0;
  /// Out: the relaxed puzzle's switch from a saved search cut for it
  /// (SlideSettings::freeDisk) could not go on, why in words: its guard
  /// found an arrangement of an end's first level (SlideSettings::
  /// wallExtra), or the cut kept too few levels for its wall. Such a search
  /// cannot take more levels along, so findSlidePath carries it on as the
  /// board's own instead, in the same run: a window of the board's keys (the
  /// ranked or linked window) from the levels the cut kept, named without
  /// the relaxed puzzle, which a later run asked for the relaxed puzzle
  /// carries on as it is. Kept through that run once that window is made
  /// or carried on, whatever it comes to; empty for any other, and where a
  /// stop or a refusal came before (a stop before it was begun: the run
  /// Stopped, the cut search as the cut left it).
  std::string boardWindowWhy;
  /// Out, for a search carried on as the relaxed puzzle's from a saved
  /// search that keeps every level: of each end whose first level this run
  /// made (or began, where the guard ended it), what that level found again
  /// in the levels taken along, in the order the levels were made.
  std::vector<SlideWallRepeats> wallRepeats;
  /// Out, with an offload folder (SlideSettings::offload): the level files
  /// moved there in this run and their bytes; the time the search waited
  /// between two levels for the moves to catch up (the disk it works on
  /// short of room meanwhile); and, when the moves stopped for the run (the
  /// folder could not be written, or is full), why, else empty.
  unsigned int offloadedFiles = 0;
  std::uint64_t offloadedBytes = 0;
  std::uint64_t offloadWaitMs = 0;
  std::string offloadStoppedWhy;
  /// Out, for Disk when the level search stopped before a level that would
  /// not fit its disk (not for a failed write, nor a saved search that
  /// could not be read): the sizes, whether the offload folder would let it
  /// go on (decision 0054), and, saved, what Free Disk and Continue would do
  /// (freeDiskOffers). None otherwise.
  std::optional<SlideDiskStop> diskStop;
  /// Out, for the level search: of a saved search carried on with a move
  /// a pause cut short, the room that move had as it was taken up, before
  /// it went on (D.6; diskStop's halfBuilt where it had none). None where
  /// no kept work was taken up for the move made next, or no disk was
  /// chosen (no folder).
  std::optional<SlideHalfBuiltRoom> halfBuiltRoom;
  /// Out: what went wrong, for Disk.
  std::string error;
  /// Out, for Disk: the budget was held to the disk's free space, or a
  /// file could not be written, so a larger budget would not have helped.
  bool diskHeldToFree = false;
};

/// The one sliding solver's name (the GUI's Solver Type for a sliding
/// puzzle, shapelogic_cli's --solver).
inline constexpr std::string_view kSlidingSolverName = "Sliding Puzzle Solver";

/// What a sliding solve asks of each search (the solve thread's sliding
/// flags: PAR_NESTED_SLIDES, PAR_PARTIAL_NESTED, PAR_HIGH_MEMORY, with
/// PAR_FULL_SEARCH always on; and vertical moves, which the original, whose
/// trays were one layer deep, did not have), and where the search keeps
/// its levels.
struct SlidingOptions : SlideSettings {
  /// A piece with neither a start nor a goal on the board may be placed in
  /// any quarter turn in its layers, not only as drawn; with
  /// mirroredOrientations, also their mirror images (partTransforms in
  /// shapelogic/model/sliding.h). Every piece keeps its orientation as it slides.
  bool anyOrientation = false;
  /// Plays a part only with anyOrientation.
  bool mirroredOrientations = false;
  /// Hold the stops to the grid slideGridFor finds for the problem, when
  /// it finds one (the Solver's Automatically use optimized paths): a
  /// smaller search, whose path may have more than the fewest moves.
  bool optimizedPaths = false;
  /// A/B switch: SlideSearch::grid of this size, whether or not the board
  /// fits it; above 1 it takes the place of optimizedPaths' grid.
  int grid = 0;
  /// Efficiency mode (the Solver's Efficiency mode; docs/SLIDE-EFFICIENCY-PLAN.md),
  /// for a puzzle with many pieces and many moves: with nested slides on a
  /// grid (optimized paths), each search keeps a window of
  /// kSlideEfficiencyWindow levels and makes its path of two halves
  /// (SlideSettings::window), keys an arrangement by its rank where the
  /// board has a cell model (ranked), searches the relaxed puzzle where it
  /// has one (relaxed; with windowFromSaved too, where the board's own
  /// saved search is carried on as the relaxed puzzle's); each level is
  /// made in as many parts as the disk needs (parts 0), as in every search.
  /// A window or a number of parts set as well is kept.
  /// Without nested slides or a grid it plays no part
  /// (efficiencyApplies), and a search that cannot go from both ends runs
  /// as it does without it (each option says so of itself). slideSettingsFor
  /// gives the settings it makes. Since docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md
  /// (the search type apart from its storage) it is read as relaxedPuzzle
  /// and newestOnly together where it applies, the same settings and so the
  /// same names, and as neither where it does not: a problem saved with it
  /// finds and carries on the same search.
  bool efficiency = false;
  /// The search type Relaxed (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The
  /// model"): with nested slides on a grid, the relaxed puzzle
  /// (SlideSettings::relaxed) in its ranked keys (ranked), as Efficiency
  /// mode asks for it. Like those two, part of a search's name whenever it
  /// applies, whether or not the board has the relaxed puzzle (where it has
  /// none, the search is Optimized Paths' but named apart: what a problem
  /// saved with Efficiency mode on was named). Without nested slides or a
  /// grid it plays no part, in the search or its name.
  bool relaxedPuzzle = false;
  /// Keep only the newest moves from the first move (the storage, docs/
  /// PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model"): with nested slides, a
  /// window of freeDiskWindow levels (SlideSettings::window: Efficiency
  /// mode's 3 on a grid, kSlideFullWindow for a full search), in the keys
  /// the search has by default (rankedDefault; with relaxedPuzzle, its
  /// ranked keys). So it names the search Free Disk and Continue makes at a
  /// disk stop that keeps the search's puzzle (freeDiskOffers' freeDisk),
  /// and with relaxedPuzzle the one it makes as the relaxed puzzle
  /// (freeDiskRelaxed) and Efficiency mode's. A window set as well is kept.
  /// Without nested slides it plays no part; a search that cannot go from
  /// both ends has no window whatever this says.
  bool newestOnly = false;
  /// A/B switch, for comparisons and the tests that compare the two: a
  /// search with nested slides on a grid keeps the keys it had before
  /// ranked keys were its default (a field for each piece, the copies of a
  /// piece packed where that takes fewer bits), so slideSettingsFor does not
  /// set SlideSettings::rankedDefault. Such a solve neither begins a search
  /// in ranked keys nor carries on one saved in them by the default
  /// (`ranked` asks for them as ever). No part with Efficiency mode, whose
  /// keys are ranked by `ranked`.
  bool packedKeys = false;
};

/// Whether a solve's searches with nested slides on a grid run in ranked
/// keys where they fit without being asked (slideSettingsFor sets
/// SlideSettings::rankedDefault): decision 0053's follow-up, which measured
/// them no slower and smaller.
inline constexpr bool kSlideRankedByDefault = true;

/// Whether Efficiency mode changes the searches of a solve with these
/// options on a grid of `grid` (searchGrid's answer): asked for, with
/// nested slides, on a grid.
[[nodiscard]] bool efficiencyApplies(const SlidingOptions& options, int grid);

/// The settings a solve's searches run with: the options' own, those
/// Efficiency mode sets where it applies (SlidingOptions::efficiency), those
/// relaxedPuzzle and newestOnly set (the same as Efficiency mode's where
/// both apply), and otherwise ranked keys where they fit for a search with
/// nested slides on a grid (SlideSettings::rankedDefault;
/// SlidingOptions::packedKeys keeps the keys of before).
[[nodiscard]] SlideSettings slideSettingsFor(const SlidingOptions& options, int grid);

/// Whether a solve's searches with these options on a grid of `grid` keep
/// a window of levels (slideSettingsFor's window: newestOnly, Efficiency
/// mode, or a window asked for), so that a run with windowFromSaved makes
/// one from a saved search that keeps every level: a switch is asked.
[[nodiscard]] bool windowApplies(const SlidingOptions& options, int grid);

/// The options that a paused solve's switch to newest moves only is asked
/// with, for Continue's plans (pendingCarryPlan, pendingSavedAs): these where
/// they keep a window (windowApplies), else these with Efficiency mode on
/// (the relaxed puzzle where the board has one), as the switch was asked
/// before the search type and its storage were apart.
[[nodiscard]] SlidingOptions windowOptionsOf(const SlidingOptions& options, int grid);

/// The options of the saved search that keeps every level which a search
/// with these options may have been switched from (a switch at a disk stop
/// or at Continue): newestOnly, Efficiency mode, windowFromSaved and
/// relaxedFromWindow off, and, where the switch was to the relaxed puzzle,
/// relaxedPuzzle off too (`relaxedOff`). Efficiency mode off leaves the
/// relaxed puzzle off as it was.
[[nodiscard]] SlidingOptions fullOptionsOf(const SlidingOptions& options, bool relaxedOff);

/// The grid optimized paths would hold a sliding problem's stops to, and
/// how far it narrows them.
struct SlideGrid {
  /// Cells a side (SlideSearch::grid); 0 when the board fits no grid that
  /// leaves fewer stops.
  int size = 0;
  /// The places the problem's pieces can stop on the empty board, summed
  /// over the pieces: all of them, and those the grid leaves.
  std::uint64_t stops = 0;
  std::uint64_t gridStops = 0;
};

/// What of a sliding solve's options decides which saved search its
/// searches are (decision 0043; cleanup item 19.1): the one list of it. A
/// search is saved under a name made of these (nameSpace, which is handed
/// the options in this form alone), and Continue is refused when one of
/// them is not what the paused run's was (namesDiffer, which walks every
/// member): an option that is part of the name and not of the refusal
/// would make Continue search from the first move beside the saved search.
/// So an option that changes the name, by whatever way, becomes a member
/// here, with its row in slideNameValues. The values are the ones the
/// search works with: an option that plays no part without another is off
/// without it.
struct SlideNaming {
  // Part of the name as they are.
  /// Nested slides; partially nested slides bring them.
  bool nested = false;
  bool partialNested = false;
  bool verticalMoves = false;
  // Part of it through the start layouts the assembler gives the search.
  bool anyOrientation = false;
  /// Only with anyOrientation.
  bool mirroredOrientations = false;
  /// The grid of the optimized paths (searchGrid); 0 for none.
  int grid = 0;
  bool likePiecesApart = false;
  // The A/B switches that choose the key and the tables the name is made
  // over, or the search over text keys, which is saved under none.
  SlidePacking packing = SlidePacking::Auto;
  unsigned int minKeyBits = 0;
  bool plainKeys = false;
  bool gridStopsApart = false;
  bool legacy = false;
  /// The window of levels (SlideSettings::window, at least kSlideMinWindow);
  /// 0 for none, and with oneEnd, whose search has none.
  unsigned int window = 0;
  /// Ranked keys asked for (SlideSettings::ranked), whether or not the
  /// board has them. (The name of a search that is the relaxed puzzle's
  /// leaves it out, and a search that runs in ranked keys without having
  /// been asked for them by this, SlideSettings::rankedDefault's, is named
  /// as if it had: searchKeyOf.)
  bool ranked = false;
  /// The relaxed puzzle asked for (SlideSettings::relaxed), whether or not
  /// the board has it; off with oneEnd, whose search is never relaxed.
  bool relaxed = false;
};

/// One member of SlideNaming: what a refusal calls it, and its value as a
/// number.
struct SlideNameValue {
  std::string_view label;
  std::uint64_t value = 0;
};

/// How many members SlideNaming has.
inline constexpr std::size_t kSlideNameValues = 15;

/// Every member of `naming`, in the order a refusal tells them.
[[nodiscard]] std::array<SlideNameValue, kSlideNameValues> slideNameValues(
    const SlideNaming& naming);

/// The naming of the searches run with `settings` on a grid of `grid`
/// (SlideSearch::grid, or what searchGrid found): a search's own, which
/// knows nothing of the orientations its start was made with.
[[nodiscard]] SlideNaming slideNaming(const SlideSettings& settings, int grid);

/// The naming of a solve's searches: its options' on a grid of `grid`
/// (searchGrid's answer for them), with the orientations.
[[nodiscard]] SlideNaming slideNaming(const SlidingOptions& options, int grid);

/// The members that differ between two namings, by their labels: empty
/// when both name the same searches.
[[nodiscard]] std::vector<std::string_view> namesDiffer(const SlideNaming& a,
                                                        const SlideNaming& b);

/// The steady clock in milliseconds, never 0 (SlideSearch::pickingUpSince).
[[nodiscard]] std::int64_t slideClockMs();

/// The grid for optimized paths: the largest size above 1 that divides the
/// board's floor (its bounding box) in x and y, for which at least one
/// piece measures a multiple of it in x and y (a block) and every such
/// piece starts and fills its goals on the grid's lines, and which leaves
/// fewer stops. Each piece's offsets are found as SlideSearch::grid finds
/// them, from the starts and goals stamped. None for a problem whose result
/// is no start/goal shape, or that has no starts.
[[nodiscard]] SlideGrid slideGridFor(const Puzzle& puzzle, const Problem& problem);

/// Whether the problem's board has the relaxed puzzle (SlideSearch::relaxed)
/// for a search with nested slides (not partially nested, the other options
/// at their defaults) on the grid slideGridFor finds, worked out from the
/// layout its starts give (startLayout): empty when it has, else why not
/// (no grid, no whole start layout, or the relaxed tables' own reason:
/// SlideSpace's unrelaxedWhy). Searches nothing; for the front end to offer
/// the search type before a solve (sliding.gridAdvice).
[[nodiscard]] std::string slideRelaxedWhy(const Puzzle& puzzle, const Problem& problem);

/// The grid a solve's searches use: options.grid when above 1, else with
/// optimizedPaths the size slideGridFor finds (0 when none), else 0.
[[nodiscard]] int searchGrid(const Puzzle& puzzle, const Problem& problem,
                             const SlidingOptions& options);

/// A search set up as the options say (nested, partialNested,
/// verticalMoves, highMemory, memoryBytes, workDir, diskBudget, the
/// switches; slideSettingsFor) on a grid of `grid` (searchGrid's answer;
/// options.grid above 1 takes its place); the rest is the caller's.
[[nodiscard]] SlideSearch slideSearchFor(const SlidingOptions& options, int grid);

/// A path with the fewest moves from the start assembly to the goal of
/// problem `problem` (whose result is the tray): a separation of one node
/// whose states are the pieces' placements (where the assembly puts them,
/// not shifts from it), start first. None when no path is found within the
/// search's limits; search.outcome says why.
///
/// A search with a window of levels (SlideSettings::window) keeps no levels
/// to trace a path back through. Where its two ends meet (search.meeting),
/// the path is made of two halves, each searched as a start of its own:
/// from the start to the arrangement the ends met at, and from that
/// arrangement to the goal, joined there with every copy of a piece kept as
/// the first half left it. A half is a search that keeps every level, with
/// its path; one that runs out of the disk or the memory it may fill is
/// searched with a window of levels in its turn and split again. The
/// meeting is saved in the search's folder, and the first half's path once
/// it is made, so a search stopped in a half is carried on there. With
/// SlideSettings::meetingOnly the halves are not searched: none, and
/// SlideOutcome::Met (the goal is reached, and there is no path to give).
///
/// A search of the relaxed puzzle (SlideSettings::relaxed) finds the relaxed
/// puzzle's path, halves and all; it is replayed on the board, so the path
/// given is the board's, every step a move (SlideSearch::relaxedMoves and
/// addedMoves tell how far it is from the relaxed one).
[[nodiscard]] std::optional<Separation> findSlidePath(const Puzzle& puzzle, const Problem& problem,
                                                      const Assembly& start, SlideSearch& search);

/// findSlidePath with the default search, and nested slides or not.
[[nodiscard]] std::optional<Separation> findSlidePath(const Puzzle& puzzle, const Problem& problem,
                                                      const Assembly& start, bool nested = false);

/// Whether carrying on this start's saved search (findSlidePath with
/// `resume`) would go on from the start alone where a new search would go
/// from both ends: a search with nested slides saved with the stops of a
/// grid cell as one, which has no moves backwards (every such search saved
/// before decision 0033), of a start whose search from both ends is
/// possible. `search` gives the options, as for findSlidePath; nothing is
/// searched or changed.
[[nodiscard]] bool savedFromStartAlone(const Puzzle& puzzle, const Problem& problem,
                                       const Assembly& start, const SlideSearch& search);

/// The same of a paused solve: whether it holds of a start the problem
/// keeps for the next run (Problem::getPending), searched as a solve with
/// these options would (slideSearchFor, the grid searchGrid finds).
[[nodiscard]] bool pendingFromStartAlone(const Puzzle& puzzle, const Problem& problem,
                                         const SlidingOptions& options);

/// Which mode the saved searches of a paused solve's starts were made in
/// (pendingSavedAs), for Continue (sliding.resumeAdvice).
enum class SlideSavedAs : std::uint8_t {
  /// Nothing saved under any of the names below.
  None,
  /// A search of Efficiency mode off (one that keeps every level, where it
  /// goes from both ends with nested slides): carried on so, or with
  /// Efficiency mode and windowFromSaved made into one with a window.
  Full,
  /// A search of Efficiency mode, begun so.
  Efficiency,
  /// A search of Efficiency mode's window and keys that is no search of
  /// the relaxed puzzle, named without it: made from a saved search of
  /// Efficiency mode off (windowFromSaved) before such a search was carried
  /// on as the relaxed puzzle's. Carried on with both, as it is.
  Window,
  /// A search of Efficiency mode off cut for Free Disk and Continue
  /// (SlideSettings::freeDisk): its state names only the levels a switch
  /// takes. Carried on only by a run with windowFromSaved, which makes the
  /// search with a window of levels from it.
  Cut,
};

/// What of a paused solve's starts (Problem::getPending) has a search
/// saved, searched as a solve with these options would be but for their
/// storage, which is tried each way: a search with a window as these
/// options keep it (windowOptionsOf: theirs, else Efficiency mode's) first
/// (begun so, then one named without the relaxed puzzle), then one that
/// keeps every level (fullOptionsOf; with relaxedPuzzle, of that puzzle
/// first, then of the board's own; Cut where that was cut for Free Disk and
/// Continue: savedCutFolder). Cut
/// where any pending start's search is cut, even if others' are not: a run
/// with windowFromSaved switches those too, while a run without it would
/// refuse the cut one, so Continue must be told of the cut.
/// With no window applying (windowApplies), Full, Cut or None. Nothing is
/// searched or changed.
[[nodiscard]] SlideSavedAs pendingSavedAs(const Puzzle& puzzle, const Problem& problem,
                                          const SlidingOptions& options);

/// Whether a start of a paused solve (Problem::getPending) has a search
/// saved under the name a solve with these options gives its search
/// (slideSearchFor, the grid searchGrid finds): its own saved search, not
/// one it would be made from (windowFromSaved plays no part). For
/// Continue's refusal: a search that keeps every level which Efficiency
/// mode's Continue carried on may be carried on as it was only while it is
/// there (the search made from it deletes it: SlideSettings::keepSaved).
/// Nothing is searched or changed.
[[nodiscard]] bool pendingSavedNamed(const Puzzle& puzzle, const Problem& problem,
                                     const SlidingOptions& options);

/// The search type (decision 0055): what a sliding search searches, the
/// one thing chosen that can change the answer.
enum class SlideSearchType : std::uint8_t {
  /// Every stop: no grid.
  Full,
  /// The stops of the grid (optimized paths), of the board's own puzzle.
  Optimized,
  /// The relaxed puzzle on the stops of the grid.
  Relaxed,
};

/// A paused solve's saved search that the options Continue is given do not
/// name (foundSaved; sliding.resumeAdvice's found).
struct SlideFound {
  /// The options given, with the members the Solver's boxes set that name
  /// a search (nested, partialNested, verticalMoves, anyOrientation,
  /// mirroredOrientations, optimizedPaths, relaxedPuzzle) as the saved
  /// search was made with them: what Continue carries it on with. Their
  /// storage is the options given's (efficiency read as newestOnly).
  SlidingOptions options;
  /// What the saved search searches.
  SlideSearchType type = SlideSearchType::Full;
  /// pendingSavedAs of `options`: never None.
  SlideSavedAs storage = SlideSavedAs::None;
  /// The labels (slideNameValues) of those members that differ between
  /// `options` and the options given, in that order.
  std::vector<std::string_view> differ;
  /// The folders of the saved search found, every start's (those that
  /// `options` name as `storage`): not the problem's other saved searches,
  /// such as the one a relaxed switch keeps until the search made from it
  /// no longer needs it. savedSummaryOf tells what they hold.
  std::vector<std::string> folders;
};

/// Where the options given name no saved search of a paused solve's starts
/// (pendingSavedAs None) while the problem has saved searches, the one
/// found under the members the Solver's boxes set (SlideFound::options):
/// first those of `run`, the last run of a solve paused in memory, when
/// given; then, nearest first, the sets of them the boxes can make, one
/// member changed first, then two and so on, the earlier box first (nested
/// slides, partially nested, vertical moves, any orientation, mirrored,
/// optimized paths, the relaxed puzzle), as the Solver once tried them one
/// call each. A set counts only where what is saved under it is of the
/// type it names (pendingSavedAs also finds the relaxed puzzle's window
/// under the board's own type, and the board's own search under Relaxed):
/// the set that names that type is found as well. Nothing when the options
/// name a saved search, when nothing is saved, and when no set names what
/// is (a search named by an A/B switch of the command line). Nothing is
/// searched or changed.
[[nodiscard]] std::optional<SlideFound> foundSaved(const Puzzle& puzzle, const Problem& problem,
                                                   const SlidingOptions& options,
                                                   const SlidingOptions* run = nullptr);

/// The words of Continue's refusal of options that name another search
/// than the paused one (decision 0043), with the labels of the options
/// that differ (namesDiffer's).
[[nodiscard]] std::string otherSearchRefusal(const std::vector<std::string_view>& differ);

/// What a search with a window of levels asked to begin from a saved search
/// that keeps every level (SlideSettings::windowFromSaved, Efficiency mode's
/// Continue) would make of that saved search (slideCarryPlan).
enum class SlideCarryOn : std::uint8_t {
  /// Nothing: no such saved search of the start, the search with the window
  /// is saved already (it is carried on as it is), or the search could not
  /// be made from it (SlideCarryPlan::why).
  None,
  /// The relaxed puzzle's search, carried on from the board's own: each
  /// end's newest levels written again in the relaxed puzzle's keys, with
  /// the wall (docs/SLIDE-RELAXED-SWITCH-PLAN.md); sorted again from a
  /// search saved without ranked keys, in one pass from one saved in them.
  Relaxed,
  /// A search of the board's own puzzle in ranked keys: the window's levels
  /// written again in them (from a search saved without them, where ranked
  /// keys were asked for by name).
  Ranked,
  /// A search in the saved search's own keys: the window's levels linked
  /// to its files (copied where the volume has no links). Also Efficiency
  /// mode's window of ranked keys on a board with no relaxed puzzle, from
  /// the search saved in ranked keys.
  Linked,
};

/// One level file a switch takes from the saved search (SlideCarryPlan).
struct SlideCarryLevel {
  /// The end it is a level of (0 the start's), which level, its bytes as
  /// they are, and whether it is a level of the wall (looked up by the
  /// first level made at its end, then deleted) rather than of the window.
  int side = 0;
  unsigned int level = 0;
  std::uint64_t bytes = 0;
  bool wall = false;
};

/// What a switch would do, worked out with nothing written
/// (slideCarryPlan): the same plan and room check the switch itself makes
/// (convertToWindow's planWindow, and for levels written again the room
/// check of windowFromBoard and windowFromUnranked).
struct SlideCarryPlan {
  SlideCarryOn carryOn = SlideCarryOn::None;
  /// The saved search it takes from, and the folder it would make; empty
  /// with None.
  std::string from;
  std::string into;
  /// How deep each end of the saved search is, the start end's first.
  std::array<unsigned int, 2> depth{};
  /// The window of levels the saved search keeps, where it is the board's
  /// search with a window carried on as the relaxed puzzle's (the later
  /// relaxed switch: SlideSettings::relaxedFromWindow); 0 where it keeps
  /// every level.
  unsigned int window = 0;
  /// The level files it takes, the oldest first (as written), and their
  /// bytes as they are.
  std::vector<SlideCarryLevel> levels;
  std::uint64_t bytes = 0;
  /// Levels written again (Relaxed, Ranked): the disk that takes at its
  /// most (the files written and, while one is written, its runs; from a
  /// saved search in ranked keys, written in one pass, `bytes` itself), and
  /// the disk the search may use in its work folder, what an earlier switch
  /// that was cut short left behind counted as free (the switch removes it
  /// first). Both 0 for Linked, which takes none (or the files' bytes where
  /// it copies).
  std::uint64_t room = 0;
  std::uint64_t roomFree = 0;
  /// Why the switch would be refused for room (the switch's own words),
  /// else empty: then it writes nothing.
  std::string roomWhy;
  /// What Free Disk and Continue (SlideSettings::freeDisk) would do before
  /// this switch: its room beside the saved search and with the cut, by the
  /// same function as the switch (detail::switchRoomFor). Told whatever the
  /// search's freeDisk says; none with None.
  std::optional<SlideFreeDisk> freeDisk;
  /// With None: why nothing would be made, where something is saved that
  /// the switch would take from but could not (planWindow's refusal, a
  /// search that goes from the start alone); empty where nothing of the
  /// kind is saved.
  std::string why;
  /// With None because the search with the window is saved already (in
  /// `madeInto`): the saved search that keeps every level it was made from,
  /// where that is still saved beside it, found as the switch finds it
  /// (the same tables without the window, else the board's own search for
  /// the relaxed puzzle's, in ranked keys first, the one without ranked
  /// keys for ranked keys);
  /// both empty otherwise. Not told by sliding.resumeAdvice: what a run of
  /// that search carries on beside (carrySource).
  std::string madeFrom;
  std::string madeInto;
  /// Of `madeFrom` made by the later relaxed switch (SlideSettings::
  /// relaxedFromWindow): the window of levels that search keeps, as the
  /// state of the search made names it; 0 for one that keeps every level.
  unsigned int madeFromWindow = 0;
};

/// What findSlidePath with `search` (its windowFromSaved on) would make of
/// the saved search of `start` that keeps every level, worked out as
/// findSlidePath goes through its attempts and with the same functions,
/// nothing searched, written or changed: its state is read and its level
/// files looked at, no more. carryOn None where the search would not be
/// made from one (nothing saved, the search with the window saved already,
/// the search held to one end, a refusal: `why`).
[[nodiscard]] SlideCarryPlan slideCarryPlan(const Puzzle& puzzle, const Problem& problem,
                                            const Assembly& start, const SlideSearch& search);

/// slideCarryPlan of a paused solve, for Continue with a switch to newest
/// moves only (sliding.resumeAdvice): the first start the problem keeps for
/// the next run (Problem::getPending) whose saved search would be made into
/// one with a window, searched as a solve with these options' switch
/// (windowOptionsOf: theirs where they keep a window, else Efficiency
/// mode's) and windowFromSaved on would be (slideSearchFor, the grid
/// searchGrid finds); with relaxedFromWindow, a paused search with a window
/// made the relaxed puzzle's. carryOn None where no window applies
/// (windowApplies), where nothing is paused, or where no start has such a
/// saved search (`why` the first refusal's, where there is one).
[[nodiscard]] SlideCarryPlan pendingCarryPlan(const Puzzle& puzzle, const Problem& problem,
                                              const SlidingOptions& options);

/// What Free Disk and Continue would do with the saved search of `start`
/// that `full` keeps every level of (SlideDiskStop's freeDisk and
/// freeDiskRelaxed, set in `stop`): the two switches' plans (slideCarryPlan)
/// with `full`'s settings, windowFromSaved and freeDisk: with `full`'s
/// puzzle and keys and a window of freeDiskWindow levels, and on a grid as
/// the relaxed puzzle in ranked keys with a window of kSlideEfficiencyWindow
/// (Efficiency mode's switch), their room by the switch's own check
/// (SlideCarryPlan::freeDisk). Both none where `full` has a window, no
/// nested slides, or one end, and each where its switch makes nothing of
/// the saved search; the relaxed one also for a full search (no grid),
/// where its switch is not the relaxed puzzle's (the board has none) or
/// `full` searches the relaxed puzzle. findSlidePath calls it at such a
/// search's disk stop. Nothing is searched or written.
void freeDiskOffers(const Puzzle& puzzle, const Problem& problem, const Assembly& start,
                    const SlideSearch& full, SlideDiskStop& stop);

/// The window of levels Free Disk and Continue keeps when it switches a
/// search that keeps every level, keeping its puzzle, on a grid of `grid`
/// (SlideSearch::grid; searchGrid): with optimized paths (above 1)
/// Efficiency mode's, kSlideEfficiencyWindow; for a full search
/// kSlideFullWindow, whose oldest level is the window's edge
/// (SlideSearch::windowEdgeRepeats).
[[nodiscard]] unsigned int freeDiskWindow(int grid);

/// The saved search a run of `start` with these options carries on from,
/// as Continue with a switch to newest moves only does after a pause (any
/// whose options keep a window: windowApplies): `full`, the folder of
/// the saved search that keeps every level (or, for the later relaxed
/// switch, its window: `fromWindow`) which the switch reads
/// (slideCarryPlan's `from`, with windowFromSaved on), or which the search
/// with the window saved already was made from and is still saved beside
/// it (its `madeFrom`); `window`, the folder of that search with the window
/// (made, or to be made). Both empty where the run carries no such search
/// on (no window kept, nothing of the kind is saved, the search was begun
/// with its window from the first move). Nothing is written.
/// What SolveSession's Abort keeps (docs/SLIDE-RELAXED-SWITCH-PLAN.md,
/// stage 6).
struct SlideCarrySource {
  std::string full;
  std::string window;
  /// The window of levels `full` keeps where it is a search with a window
  /// carried on as the relaxed puzzle's (the later relaxed switch:
  /// SlideSettings::relaxedFromWindow); 0 where it keeps every level.
  unsigned int fromWindow = 0;
};
[[nodiscard]] SlideCarrySource carrySource(const Puzzle& puzzle, const Problem& problem,
                                           const Assembly& start, const SlidingOptions& options);

/// What checkSlideMovesBack found.
struct SlideBackCheck {
  /// False when nothing was checked: the search of this problem does not
  /// make its moves backwards (SlideSearch::meetFrom), the tables do not
  /// fit 64 bits, or more arrangements than the limit can be reached.
  bool checked = false;
  /// The arrangements reached from the start, and the moves between them.
  std::uint64_t arrangements = 0;
  std::uint64_t moves = 0;
  /// Moves made backwards that were told one-way (no move leads back).
  std::uint64_t oneWay = 0;
  /// Moves the backward side did not give; arrangements it gave that no
  /// move leads from; and moves it told two-way that no move undoes. All 0
  /// when the moves made backwards are exactly the moves.
  std::uint64_t missing = 0;
  std::uint64_t extra = 0;
  std::uint64_t wronglyTwoWay = 0;
};

/// For the tests: the moves the search from the goal makes backwards with
/// nested slides, checked against the moves themselves over every
/// arrangement reached from the start (at most `limit`). `search` gives
/// the options, as for findSlidePath; nothing is searched or saved.
[[nodiscard]] SlideBackCheck checkSlideMovesBack(const Puzzle& puzzle, const Problem& problem,
                                                 const Assembly& start, const SlideSearch& search,
                                                 std::uint64_t limit);

/// What checkSlideRelaxed found.
struct SlideRelaxedCheck {
  /// False when nothing was checked, and why: the board has no relaxed
  /// search (SlideSettings::relaxed), its arrangements with every stop told
  /// apart do not fit 64 bits, or there are more of them than the limit.
  bool checked = false;
  std::string why;
  /// The arrangements of the board, every piece at each of its stops and
  /// none on another, and the relaxed arrangements they come to.
  std::uint64_t arrangements = 0;
  std::uint64_t relaxed = 0;
  /// The relaxed moves between those, and how many of them were told
  /// one-way, forwards and backwards.
  std::uint64_t moves = 0;
  std::uint64_t oneWay = 0;
  std::uint64_t oneWayBack = 0;
  /// The relaxed moves against the board's own (a relaxed arrangement's
  /// moves are the moves of every arrangement it stands for, each told by
  /// the relaxed arrangement it leads to): relaxed moves that are none of
  /// the board's, and moves of the board the relaxed ones do not give.
  std::uint64_t notOfTheBoard = 0;
  std::uint64_t missingOfTheBoard = 0;
  /// The relaxed moves against those of the search with loose stops
  /// (decision 0031's expandLoose), each arrangement it tells relaxed: the
  /// relaxed arrangements compared (0 when the tables with loose stops do
  /// not fit 64 bits) and those whose moves differ.
  std::uint64_t looseCompared = 0;
  std::uint64_t looseDiffer = 0;
  /// The moves made backwards against the relaxed moves: moves the backward
  /// side did not give, and arrangements it gave that no move leads from.
  std::uint64_t backMissing = 0;
  std::uint64_t backExtra = 0;
  /// Moves told two-way, forwards or backwards, that no move undoes (the
  /// level search would then take an old arrangement for a new one); and
  /// moves told one-way that a move does undo (a needless look in the older
  /// levels). An arrangement told twice among one arrangement's moves.
  std::uint64_t wronglyTwoWay = 0;
  std::uint64_t needlesslyOneWay = 0;
  std::uint64_t toldTwice = 0;
  /// The relaxed puzzle's levels, breadth first over the board's own moves
  /// relaxed: how many arrangements are so many moves from the start, and
  /// so many moves before the goal (level 0 is the start, or the goal).
  std::vector<std::uint64_t> startLevels;
  std::vector<std::uint64_t> goalLevels;
  /// The fewest relaxed moves from the start to the goal; none without a
  /// path.
  std::optional<unsigned int> fewest;
};

/// For the tests: the moves of the relaxed puzzle (SlideSettings::relaxed),
/// forwards and backwards, checked over every relaxed arrangement of a
/// small board, whether the start leads to it or not: against the board's
/// own moves, against the search with loose stops, and against each other.
/// `search` gives the options, as for findSlidePath (nested slides, the
/// grid); `limit` is the most arrangements with every stop told apart.
/// Nothing is searched or saved.
[[nodiscard]] SlideRelaxedCheck checkSlideRelaxed(const Puzzle& puzzle, const Problem& problem,
                                                  const Assembly& start,
                                                  const SlideSearch& search, std::uint64_t limit);

/// How deep the board's own search is at each end when checkSlideCarriedOn
/// carries it on: its levels 0 to `start` from the start and 0 to `goal`
/// before the goal are searched, and no more (the cuts).
struct SlideCarriedCuts {
  unsigned int start = 0;
  unsigned int goal = 0;
};

/// What checkSlideCarriedOn is asked for.
struct SlideCarriedAsk {
  /// The pairs of cuts, one run each (the board is searched once for all).
  std::vector<SlideCarriedCuts> cuts;
  /// The levels of an end the first level made is looked up in, counted
  /// from the cut downwards (the cut itself is one); 0 for what a switch
  /// takes, the empty cells + 4 (SlideCarriedCheck::wallLevels).
  unsigned int wallLevels = 0;
  /// The most arrangements of the board held at once, both ends' together.
  std::uint64_t limit = 0;
  /// The most levels made past a cut at an end; 0 for as many as it takes
  /// until the ends meet or one runs out.
  unsigned int steps = 0;
  /// Whether the fewest moves of the board and of the relaxed puzzle are
  /// searched (off for a board too large to search to its end: then the
  /// runs say only what the levels made tell, `steps` of them).
  bool fewest = true;
  /// Whether each run also meets its ends in other orders than the level
  /// search's (SlideCarriedRun::metWider and the two after it).
  bool orders = false;
  /// Whether the levels themselves are given (SlideCarriedEnd::told,
  /// SlideCarriedLevel::keys, SlideCarriedRun::common), not only their sizes.
  bool keepSets = false;
};

/// The arrangements of an end's searched region that the moves of one level
/// reached again, of one age (SlideCarriedLevel::repeats).
struct SlideCarriedRepeats {
  /// Those reached by a move that a move undoes (told two-way), and those
  /// reached by one-way moves alone: the level search looks the first up
  /// in its newest two levels only.
  std::uint64_t twoWay = 0;
  std::uint64_t oneWay = 0;
  /// The moves that reached them (an arrangement once for each).
  std::uint64_t moves = 0;
  /// The arrangements reached, of either kind and of any age, that have a
  /// stop in this level itself: what a lookup of the level alone finds
  /// (Merge::droppedIn counts a key in each set that holds it).
  std::uint64_t inLevel = 0;
  /// What a carried-on search tells of this level when it makes the first
  /// level (SlideWallLevel), which looks the arrangements a move that can
  /// be made backwards reached and those a one-way move reached up apart,
  /// each once the cut's level and the one before are taken out: of the
  /// arrangements of this age, those a one-way move reached, another move
  /// as well or not (SlideWallLevel::oneWay; twoWay is its other count);
  /// and, of the arrangements two levels or more below the cut that have a
  /// stop in this level, those a move that can be made backwards reached
  /// and those a one-way move reached, one reached by both counted twice
  /// (SlideWallLevel::inLevel).
  std::uint64_t byOneWay = 0;
  std::uint64_t lookedUp = 0;
};

/// One level a carried-on end made past its cut.
struct SlideCarriedLevel {
  /// Its arrangements: one move from the level before, in no level before.
  std::uint64_t size = 0;
  /// The arrangements of the searched region its moves reached, by age:
  /// repeats[a] are those whose newest level is the cut - a (an arrangement
  /// is of every level that holds one of its stops), and inLevel those
  /// with a stop in level cut - a. Ages of 64 and more are counted as 63.
  std::vector<SlideCarriedRepeats> repeats;
  /// The arrangements seen before that a level search with a window of
  /// three levels would take for new: a two-way move's found in neither of
  /// the two levels before this one, a one-way move's in none of the three
  /// (the levels being ..., cut - 1, the edge, the first made, ...). Not
  /// counted for the first level made, which is looked up in the wall
  /// (SlideCarriedEnd::leaked).
  std::uint64_t outsideWindow = 0;
  /// With keepSets: the arrangements, relaxed keys in rising order.
  std::vector<std::uint64_t> keys;
};

/// One end of a run of checkSlideCarriedOn.
struct SlideCarriedEnd {
  /// The cut d: the board's levels 0 to d of this end are the searched ones.
  unsigned int cut = 0;
  /// The arrangements of the board's level d, and of its levels 0 to d.
  std::uint64_t boardEdge = 0;
  std::uint64_t boardRegion = 0;
  /// The searched region K (the levels 0 to d told relaxed) and the edge E
  /// (level d told relaxed): how many relaxed arrangements each is.
  std::uint64_t region = 0;
  std::uint64_t edge = 0;
  /// R2: the most levels between two stops of one relaxed arrangement,
  /// over those of K with no stop in level d (whose stops are all known).
  unsigned int stopSpread = 0;
  /// C1: moves from an arrangement of K outside E that leave K for an
  /// arrangement no move from E reaches. 0 when the edge is enough.
  std::uint64_t missedByEdge = 0;
  /// The arrangements of K the first level made would take for new when it
  /// is looked up in `wallLevels` levels: those its moves reach whose
  /// newest level is older than the cut - (wallLevels - 1). 0 with the
  /// levels C2 asks for; the control is a thinner wall.
  std::uint64_t leaked = 0;
  /// The levels the search made at this end before its ends met (or one
  /// ran out, or `steps` were made), in the level search's order.
  unsigned int levels = 0;
  /// The levels made past the cut, the first one move from E: those the
  /// search made and, where the end goes on, the first three whatever the
  /// search needed (the claims C2 and C3 are of them), and what the other
  /// orders made.
  std::vector<SlideCarriedLevel> made;
  /// With keepSets: the board's levels 0 to d told relaxed, each a set of
  /// relaxed keys in rising order (told[d] is E).
  std::vector<std::vector<std::uint64_t>> told;
};

/// One run of checkSlideCarriedOn: the board's search cut at a pair of
/// depths and carried on as the relaxed puzzle's.
struct SlideCarriedRun {
  SlideCarriedCuts cuts;
  /// Why the run was refused, or empty: the ends have met on the board at
  /// these cuts, or a cut is deeper than its end's levels.
  std::string refused;
  SlideCarriedEnd start;
  SlideCarriedEnd goal;
  /// C5: the relaxed arrangements both ends' regions hold before a level is
  /// made (0: none). Then, of those: the most levels below the cuts that a
  /// pair of their stops lies, (start cut - i) + (goal cut - j) over the
  /// levels i and j of the two ends that hold one (C5: at most the empty
  /// cells - 1); and the newest level of each end that holds the meeting
  /// arrangement, the lowest key of them.
  std::uint64_t commonBefore = 0;
  unsigned int commonSlack = 0;
  unsigned int commonStartLevel = 0;
  unsigned int commonGoalLevel = 0;
  /// With keepSets: those arrangements, in rising order.
  std::vector<std::uint64_t> common;
  /// H: the moves at the meeting, the start end's depth and the goal end's
  /// together; none when the ends did not meet. With commonBefore the two
  /// cuts together. `meeting` is the arrangement: the lowest key the new
  /// level shares with the other end's newest, as the level search tells;
  /// `meetingPlaces` where it has each piece (x, y, z), as the level search
  /// tells a meeting (SlideMeeting::board).
  std::optional<unsigned int> met;
  std::uint64_t meeting = 0;
  std::vector<std::array<int, 3>> meetingPlaces;
  /// An end's level came out empty before the ends met: no path.
  bool noPath = false;
  /// With SlideCarriedAsk::orders, H where the wider end is grown each
  /// time, the start end alone, and the goal end alone (C6: all are `met`).
  std::optional<unsigned int> metWider;
  std::optional<unsigned int> metStartAlone;
  std::optional<unsigned int> metGoalAlone;
};

/// What checkSlideCarriedOn found.
struct SlideCarriedCheck {
  /// False when nothing was checked, and why: the board has no relaxed
  /// puzzle (SlideSettings::relaxed), is not searched from both ends, its
  /// arrangements with every stop told apart do not fit 128 bits, or the
  /// search holds more of them than the limit.
  bool checked = false;
  std::string why;
  /// e: the cells of the board no block fills (CellModel::emptyCells).
  unsigned int emptyCells = 0;
  /// The levels of an end the first level made was looked up in (the ask's,
  /// or e + 4), and those C2 asks for (e + 3).
  unsigned int wallLevels = 0;
  unsigned int wallAsked = 0;
  /// Whether the start and the goal of the board, told relaxed, are the
  /// relaxed puzzle's own (C4's lower bound rests on it).
  bool endsAgree = false;
  /// DB and DR: the fewest moves of the board and of the relaxed puzzle
  /// (with SlideCarriedAsk::fewest; none without a path).
  std::optional<unsigned int> fewestBoard;
  std::optional<unsigned int> fewestRelaxed;
  /// The arrangements in each level of the board's search from the start
  /// and before the goal, and of the relaxed puzzle's own, as far as each
  /// was searched (level 0 is the start, or the goal).
  std::vector<std::uint64_t> boardStart;
  std::vector<std::uint64_t> boardGoal;
  std::vector<std::uint64_t> relaxedStart;
  std::vector<std::uint64_t> relaxedGoal;
  /// One for each pair of cuts asked, in order.
  std::vector<SlideCarriedRun> runs;
};

/// For the tests, the judge of a full search carried on as the relaxed
/// puzzle's (docs/SLIDE-RELAXED-SWITCH-PLAN.md, the claims C1 to C6), in
/// memory by the plainest means: the board's own search from both ends to
/// each pair of cuts (nested slides, every stop told apart); its levels
/// told relaxed (the searched region K of each end and its edge E); and the
/// relaxed puzzle searched outward from K, a level at a time from the
/// narrower end as the level search goes, until the ends meet. Every level
/// is made against everything seen (no window, no wall), so its sets are
/// what a carried-on search must make, and the counts say what a window of
/// three levels and a wall of `wallLevels` would have missed. `search`
/// gives the options, as for findSlidePath (nested slides, the grid).
/// Nothing is saved.
[[nodiscard]] SlideCarriedCheck checkSlideCarriedOn(const Puzzle& puzzle, const Problem& problem,
                                                    const Assembly& start,
                                                    const SlideSearch& search,
                                                    const SlideCarriedAsk& ask);

/// Which arrangements checkCellRanks ranks.
struct SlideRankSet {
  /// Every arrangement of the pieces at their stops, none on another (for
  /// small boards); else those the moves reach, as below.
  bool every = false;
  /// The tables with loose stops (decision 0031), as a search from the
  /// start alone has them; else every stop apart, as from both ends.
  bool looseStops = false;
  /// The moves from the start; and from the goal, made backwards, where
  /// the moves can be (0: none from the goal). kAllMoves: until no level
  /// is left.
  static constexpr unsigned int kAllMoves = ~0U;
  unsigned int fromStart = kAllMoves;
  unsigned int fromGoal = 0;
  /// The most arrangements ranked.
  std::uint64_t limit = 1000000;
};

/// What checkCellRanks found.
struct SlideRankCheck {
  /// Whether the board has a cell model with a rank below 2^64, and why
  /// not when it has none.
  bool modeled = false;
  std::string why;
  /// The model (its cells, pieces and bits); the bits a rank takes, those
  /// it would take without the stops in the empty cells, and the bits of
  /// the search's own key.
  std::string model;
  unsigned int bits = 0;
  unsigned int relaxedBits = 0;
  unsigned int keyBits = 0;
  /// The count the ranks are below, and the start's rank (none when the
  /// rank refuses it): what pins the numbering.
  std::uint64_t count = 0;
  std::optional<std::uint64_t> startRank;
  /// Whether every arrangement asked for was ranked (none left out by the
  /// limit), and how many were.
  bool complete = false;
  std::uint64_t arrangements = 0;
  /// Whether they include arrangements reached from the goal.
  bool fromGoal = false;
  /// Arrangements the rank refused; those whose rank is not below the
  /// count or does not unrank to them; ranks two arrangements share. All 0
  /// when every arrangement has a rank of its own that gives it back.
  std::uint64_t refused = 0;
  std::uint64_t wrong = 0;
  std::uint64_t shared = 0;
};

/// For the tests: the cell model of the board (docs/SLIDE-EFFICIENCY-PLAN.md,
/// stage 5) and its rank checked over arrangements of the board: unrank of
/// rank gives each back, and no two share a rank. `search` gives the
/// options, as for findSlidePath (its grid, nested slides, packing);
/// nothing is searched or saved.
[[nodiscard]] SlideRankCheck checkCellRanks(const Puzzle& puzzle, const Problem& problem,
                                            const Assembly& start, const SlideSearch& search,
                                            const SlideRankSet& set);

/// What checkRelaxedOf found.
struct SlideRelaxedOfCheck {
  /// False when nothing was checked, and why: the board has no ranked keys
  /// or no relaxed puzzle, or (with SlideRankSet::every) more ranks than the
  /// limit.
  bool checked = false;
  std::string why;
  /// The count the board's ranks are below, what a rank is divided by
  /// (CellModel::relaxedDivisor), the count the relaxed puzzle's ranks are
  /// below, and the board's empty cells.
  std::uint64_t count = 0;
  std::uint64_t divisor = 0;
  std::uint64_t relaxedCount = 0;
  std::size_t emptyCells = 0;
  /// Whether every arrangement asked for was tried (none left out by the
  /// limit); how many were, and how many relaxed ranks they came to.
  bool complete = false;
  std::uint64_t arrangements = 0;
  std::uint64_t relaxed = 0;
  /// Arrangements the relaxed puzzle's keys could not tell; those whose
  /// rank divided is not the relaxed puzzle's rank of them; and neighbors,
  /// in the order of their ranks, whose divided ranks are out of order. All
  /// 0 where the identity holds.
  std::uint64_t refused = 0;
  std::uint64_t differ = 0;
  std::uint64_t outOfOrder = 0;
};

/// For the tests (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11): the identity
/// the switch of a ranked search in one pass rests on. Over arrangements of
/// the board in ranked keys, as a search from both ends has them: the rank
/// divided by CellModel::relaxedDivisor is the rank the relaxed puzzle's
/// search gives the same arrangement (its own tables and model, made as the
/// search makes them), and the divided ranks of sorted ranks are in order.
/// `set`: with `every`, every rank below the model's count that is an
/// arrangement's (its unrank ranked gives it back), whether the start leads
/// to it or not; else the arrangements the moves reach from the start and,
/// made backwards, from the goal, `limit` at most (looseStops plays no
/// part). `search` gives the options, as for findSlidePath; nothing is
/// searched or saved.
[[nodiscard]] SlideRelaxedOfCheck checkRelaxedOf(const Puzzle& puzzle, const Problem& problem,
                                                 const Assembly& start, const SlideSearch& search,
                                                 const SlideRankSet& set);

/// What a new search of a start would be saved as (searchName).
struct SlideSearchName {
  /// The folder's name in the work folder, "slide-" and sixteen hex digits;
  /// empty when nothing would be saved under a name: the search over text
  /// keys would run, the start is the goal, or the start places no piece.
  std::string folder;
  /// The key it would run in, as SlideSearch's keyWidth, packedKeys,
  /// rankedKeys, relaxedSearch and looseStops tell of a search that ran.
  unsigned int keyWidth = 0;
  bool packedKeys = false;
  bool rankedKeys = false;
  bool relaxed = false;
  bool looseStops = false;
};

/// The name the search findSlidePath would begin for this start is saved
/// under, with nothing saved to carry on: for the tests that pin the names
/// (cleanup item 19.3: a name that changes orphans every saved search).
/// `search` gives the options, as for findSlidePath; nothing is searched
/// or written.
[[nodiscard]] SlideSearchName searchName(const Puzzle& puzzle, const Problem& problem,
                                         const Assembly& start, const SlideSearch& search);

/// Bytes as the slide search's log and the CLI's lines tell them:
/// "512.0 MB", "62.31 GB" (decimal, as the disk options read).
[[nodiscard]] std::string bytesText(std::uint64_t bytes);

/// The folders in workDir holding saved searches of this problem's starts
/// (a folder each): what discardSaved deletes. Empty without a work folder.
[[nodiscard]] std::vector<std::string> savedFolders(const Puzzle& puzzle, const Problem& problem,
                                                    const std::string& workDir);

/// savedFolders of the problems whose saved searches go by the name `name`
/// (savedSearchesKey); none for the name 0.
[[nodiscard]] std::vector<std::string> savedFoldersNamed(std::uint64_t name,
                                                         const std::string& workDir);

/// The folders in offload folders (decision 0050) that the saved search in
/// `folder` names in its state, or names still as its deletion goes on
/// (removeSearchFolder): what deleting that search deletes with it. None
/// when no state is read there. Nothing is changed.
[[nodiscard]] std::vector<std::string> savedOffloadFolders(const std::string& folder);

/// Of savedFolders, the first that holds a saved search cut for Free Disk
/// and Continue (SlideSettings::freeDisk), which only a switch carries on
/// (SlideSavedAs::Cut); empty where none does. Nothing is changed.
[[nodiscard]] std::string savedCutFolder(const Puzzle& puzzle, const Problem& problem,
                                         const std::string& workDir);

/// What names this problem's saved searches (the key their states carry,
/// which savedFolders finds them by and solveLockPath is named after): the
/// problem's uid, its board with the starts and goals, its pieces and their
/// counts. A problem that comes to another key no longer finds the searches
/// saved under this one. 0 without a result.
[[nodiscard]] std::uint64_t savedSearchesKey(const Puzzle& puzzle, const Problem& problem);

/// What is saved of this problem's searches in workDir, for telling the
/// user what a paused solve has on the disk (app/unsaved_changes.h).
struct SlideSaved {
  /// savedFolders, then the folders in offload folders that their states
  /// name (decision 0050), each once.
  std::vector<std::string> folders;
  /// How many of `folders`, the last ones, are in offload folders.
  std::size_t offloaded = 0;
  /// The bytes of the files in `folders`; a level that two searches hold
  /// under two names (a search with a window of levels linked to the one it
  /// was made from) once.
  std::uint64_t bytes = 0;
  /// Of the deepest of the searches (both its ends together): how deep its
  /// start end and its goal end are, and whether it goes from both ends
  /// (of a search from the start alone the goal end's is 0). Of a search
  /// whose two ends met, the moves of the path's two halves.
  std::array<unsigned int, 2> depth{};
  bool bothEnds = false;
};

/// savedFolders with what they hold (SlideSaved): each state is read and,
/// with `bytes`, the files are looked at (without: bytes 0, and no folder
/// but the search's own is touched); nothing is changed. A folder in an
/// offload folder that cannot be reached (a drive not connected) counts no
/// bytes.
[[nodiscard]] SlideSaved savedSummary(const Puzzle& puzzle, const Problem& problem,
                                      const std::string& workDir, bool bytes = true);

/// savedSummary of the searches saved in workDir under a name
/// (savedSearchesKey) that a problem had, whatever the problem has become
/// since: what the list of changes looks for where a problem no longer goes
/// by the name its search was saved under (a shape moved in the list gives
/// it another). Nothing for the name 0.
[[nodiscard]] SlideSaved savedSummaryNamed(std::uint64_t name, const std::string& workDir,
                                           bool bytes = true);

/// savedSummary of the saved searches in `folders` alone (each a search's
/// own folder, as SlideFound::folders lists them), with the folders in
/// offload folders that their states name.
[[nodiscard]] SlideSaved savedSummaryOf(const std::vector<std::string>& folders,
                                        bool bytes = true);

/// Whether Continue would search all over again what Solve would: a paused
/// solve (the problem left solving) whose starts all wait for their search
/// (Problem::getPending), none of them searched to its end (no assembly
/// counted), and none of whose searches is saved in workDir (deleted, or
/// saved in another folder). What the assembly search went through to find
/// the starts is not counted: on a sliding board it takes moments.
[[nodiscard]] bool pausedWithNothingSaved(const Puzzle& puzzle, const Problem& problem,
                                          const std::string& workDir);

/// Deletes the saved searches of this problem's starts in workDir, if there
/// are any (a solve that starts afresh).
void discardSaved(const Puzzle& puzzle, const Problem& problem, const std::string& workDir);

/// The file a solve of this problem locks while it runs (FileLock), so
/// that one solve at a time works in the problem's search folders: two
/// would carry on, overwrite and delete each other's levels (decision
/// 0035). Named by what names the problem's saved searches, so the same
/// problem in another file, or a copy of it in this one, is the same lock.
/// Empty without a work folder or a result.
[[nodiscard]] std::string solveLockPath(const Puzzle& puzzle, const Problem& problem,
                                        const std::string& workDir);

/// The half-built move of a saved search (SLIDE-PAUSE-KEEP-WORK-PLAN, D.6):
/// what a pause kept of the move it cut short, beside the state (kPartsFile
/// and the runs and parts it names), which Continue goes on from instead of
/// making the move again.
struct SlideHalfBuilt {
  /// The saved search's folder, as given.
  std::string folder;
  /// The move: the two ends' depths in the state, and one.
  std::uint64_t move = 0;
  /// The end whose newest level it expands (0 the start's, 1 the goal's).
  unsigned int end = 0;
  /// What dropping it frees on the disk (savedPartsBytes: the sidecar and
  /// the files it names that no other name holds), and how many files go.
  std::uint64_t bytes = 0;
  std::uint64_t files = 0;
  /// The passes the move is made in (SlideSettings::parts; 1: at once), the
  /// finished ones kept, and of the pass the pause halted the arrangements
  /// of the level it had expanded (none: only finished passes kept).
  unsigned int passes = 1;
  unsigned int passesDone = 0;
  std::uint64_t blockKeys = 0;
  /// The arrangements of the level the move expands; each pass expands
  /// them all.
  std::uint64_t levelKeys = 0;
  /// The share of the move's expansion kept, 0 to 1: the finished passes
  /// and the halted one's arrangements, of every pass's.
  double share = 0;
};

/// The half-built move kept in the saved search's folder `folder`, as a
/// search carried on would take it up: a sidecar that reads, of the state
/// beside it (its search, the level it expands, the other end as deep),
/// whose files are all there. None otherwise (nothing kept; or what is
/// there is dropped by the next run, which makes the move again). Nothing
/// is changed.
[[nodiscard]] std::optional<SlideHalfBuilt> halfBuiltIn(const std::string& folder);

/// The half-built move of the saved search that Continue with `options`
/// carries on (pendingSavedAs's folders, the first that has one); none
/// where it carries none on, or nothing is kept there. Nothing is changed.
[[nodiscard]] std::optional<SlideHalfBuilt> pendingHalfBuilt(const Puzzle& puzzle,
                                                             const Problem& problem,
                                                             const SlidingOptions& options);

/// The room of a half-built move whose disk stop is `stop` (SlideDiskStop::
/// halfBuilt) as the disk is now, with the disk settings of `options` (the
/// disk the search may take, its least free space; pretendDiskBytes): its
/// files as they were then, which the stop left as they were. Nothing is
/// changed.
[[nodiscard]] SlideHalfBuiltFit halfBuiltFitNow(const SlidingOptions& options,
                                                const SlideHalfBuiltStop& stop);

/// What dropHalfBuilt did.
struct SlideDropped {
  /// A half-built move was there (halfBuiltIn) and is gone.
  bool dropped = false;
  /// The bytes it freed (SlideHalfBuilt::bytes).
  std::uint64_t freed = 0;
};

/// Drops the half-built move of the saved search in `folder`, in workDir
/// (the sidecar first, then the files it names that the state does not:
/// dropSavedParts); the saved search stays, and Continue makes the move
/// again. Done holding the lock of the search's problem (solveLockPath), so
/// never while a solve of it runs, in this program or another: refused then
/// (InvalidState); refused too where `running`, the locks of the caller's
/// own solves under way (solveLockPath of each, in workDir), names it, for
/// a solve that went on without its lock (a file system without locks).
/// Where the lock cannot be taken (FileLock::Outcome::Failed: no locks
/// there, a lock file that cannot be made), refused (IoError): nothing
/// tells whether a solve elsewhere works in the folder. Nothing kept
/// there: nothing is done. IoError where a file stays.
[[nodiscard]] Result<SlideDropped> dropHalfBuilt(const std::string& folder,
                                                 const std::string& workDir,
                                                 const std::vector<std::string>& running = {});

/// The corner points, as shifts from the start, of the route the moving
/// pieces take on step `step` of path, start and end included, with the
/// fewest straight runs. *movers gets the pieces that move: one, or an
/// outer piece and what is nested in it. Empty when the step is not such a
/// slide.
[[nodiscard]] std::vector<SlideShift> slideRoute(const Puzzle& puzzle, const Problem& problem,
                                                 const Separation& path, unsigned int step,
                                                 std::vector<unsigned int>* movers);

/// Makes anim follow each move's route, so a move that turns a corner does
/// not cut across it.
void applySlideRoutes(const Puzzle& puzzle, const Problem& problem, const Separation& path,
                      DisasmToMoves& anim);

/// What the finished picture is: each piece's placement in the last state.
/// Paths with the same key end with the pieces in the same places.
[[nodiscard]] std::string finalPlacementKey(const Separation& path);

}  // namespace sl::sliding
