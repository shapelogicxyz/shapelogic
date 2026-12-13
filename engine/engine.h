// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// shapelogic_engine: JSON-RPC 2.0 over stdio around one app::Document (decisions
/// 0003 and 0012). The main thread runs the requests one at a time and
/// polls the document's background work for events; a reader thread only
/// queues the lines of stdin.

#include "mesh_cache.h"
#include "output.h"
#include "rpc.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/explorers.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/playback.h"
#include "shapelogic/app/solution_swaps.h"
#include "shapelogic/solve/solver_type.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <istream>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace sl::engine {

/// How much of the application's log the engine writes (Settings::log).
enum class LogSetting : std::uint8_t {
  Off,    ///< none of it
  Info,   ///< every level but Debug
  Debug,  ///< every level
};

/// The engine's settings, kept across documents.
struct Settings {
  unsigned int undoDepth = 25;
  /// The threads of a solve whose options do not say; 0 every hardware thread.
  unsigned int threads = 0;
  SolverType solver = SolverType::Classic;
  /// Where a sliding search keeps its older levels (empty: in
  /// memory), and the disk they may take in GB (0: automatic). The folder
  /// starts as the user's cache folder's "sliding" (the original's default
  /// for SHAPELOGIC_SLIDE_DIR).
  std::string slideFolder = defaultSlideFolder();
  double slideDiskGB = 0;
  /// The most of slideFolder's disk those levels may take in percent (0:
  /// none), and the free space a sliding search leaves there in GB (0: its
  /// own reserve); a folder on another disk its old levels go to (empty:
  /// none) and the most they may take there, in GB and in percent of that
  /// disk, and the free space they leave there (each 0: none; decision 0050);
  /// whether a search with a window of levels (Efficiency mode) moves its
  /// window's older levels there when slideFolder's disk is full (decision
  /// 0051: SlideOffload::whenFull).
  double slideDiskPercent = 0;
  double slideMinFreeGB = 0;
  std::string slideOffloadFolder;
  double slideOffloadDiskGB = 0;
  double slideOffloadDiskPercent = 0;
  double slideOffloadMinFreeGB = 0;
  bool slideOffloadWhenFull = false;
  /// Where a stacking solve's Panex search is saved (empty: nothing is
  /// saved, and a search that outgrows memory solves by halves), and the
  /// disk its levels may take in GB (0: automatic). The folder starts as
  /// the user's cache folder's "panex" (the original's default for
  /// SHAPELOGIC_PANEX_DIR). A paused stacking solve is its saved search
  /// there: solve.continue, solve.abort, solve.status and the paused
  /// solve's export and import look for it there.
  std::string panexFolder = defaultPanexFolder();
  double panexDiskGB = 0;
  /// The memory the sliding and stacking searches running at once share,
  /// in GB (0: automatic, half the machine's memory and at least 2 GB):
  /// each gets an equal part of it (decision 0028). It takes the place of
  /// a solve's highMemory, which the original's Enable High Memory box set.
  double searchMemoryGB = 0;
  /// The most searchMemoryGB may be (a million GB), and undoDepth.
  static constexpr double kMaxSearchMemoryGB = 1e6;
  static constexpr unsigned int kMaxUndoDepth = 10000;
  /// Write the lines for the application's log on the log stream
  /// (app_log.h): the app's log file takes them. Off, only what went
  /// wrong in a notification or an analysis is written; Debug adds the
  /// searches' step by step lines (LogLevel::Debug).
  LogSetting log = LogSetting::Off;

  /// searchMemoryGB in bytes, the automatic amount for 0.
  [[nodiscard]] std::uint64_t searchMemoryBytes() const;

  /// $SHAPELOGIC_SLIDE_DIR, else the user's cache folder's "sliding", or
  /// empty without one.
  static std::string defaultSlideFolder();
  /// $SHAPELOGIC_PANEX_DIR, else the user's cache folder's "panex", or
  /// empty without one.
  static std::string defaultPanexFolder();
};

struct State;

/// solution.page's order of one problem's saved solutions, kept from one
/// page to the next (cleanup item 18.2: the pager asks for every visible
/// page at each solve.solutionsAdded, and each page sorted the whole list
/// again, by a comparison that walked both solutions' trees, under the lock
/// the solve's worker waits for).
struct PageOrder {
  /// What the order was made of: the document's revision, the problem's
  /// solutionsVersion(), and the sort asked for. Any other, and it is made
  /// again. (The version alone would not do: an analysis's results and
  /// solution.deleteDisassembly change a solution's level and moves
  /// without it, but never without a revision.)
  std::uint64_t revision = 0;
  std::uint64_t version = 0;
  int by = -1;
  bool descending = false;
  /// The solutions' indexes, sorted.
  std::vector<unsigned int> order;
  /// The solutions with a disassembly or its summary.
  unsigned int disassembled = 0;

  /// What a comparison reads of a solution, worked out once.
  struct Key {
    /// It has a disassembly or its summary.
    bool info = false;
    /// Disassembly::sumMoves().
    unsigned int moves = 0;
    /// Disassembly::getSequenceLength() of each sequence.
    std::vector<unsigned int> levels;
  };
  /// The keys by solution id, of `revision` and `by`: a solution keeps its
  /// key while the revision stands (a running solve adds and removes whole
  /// solutions, each with an id never given twice), so a list that grew is
  /// sorted with only the new solutions' trees walked.
  std::unordered_map<std::uint64_t, Key> keys;
};

/// A method: reads its params, does its work, returns its result.
using Method = Reply (*)(State&, Params&);
using MethodTable = std::map<std::string, Method, std::less<>>;

/// What the methods work on: the document and what the engine keeps
/// beside it.
struct State {
  State(Output& output, std::ostream& logs, const MethodTable& table);

  Output& out;
  /// stderr: what has no reply to go into.
  std::ostream& log;
  const MethodTable& methods;
  Settings settings;
  /// The memory the searches of every solve running at once share
  /// (settings.searchMemoryBytes(), decision 0028); every solve's options
  /// hold it, so it outlives the documents.
  std::shared_ptr<MemoryShare> memory;
  /// Always set; replaced by document.new, open and the paused import.
  std::optional<app::Document> doc;
  /// Where it was opened from or last saved to.
  std::optional<std::filesystem::path> path;

  /// The other file of a merge (merge.json): B read into a document no
  /// window shows, which is never saved, and the list of what differs
  /// between the open document and it (merge.plan). Dropped by merge.close
  /// and with the open document (replaceDocument): a list of the old
  /// document is no list of the new.
  struct MergeSide {
    app::Document doc;
    /// B's file name, as the list's words give it.
    std::string name;
    /// The list last made (merge.plan), of the open document at one
    /// revision: merge.apply refuses it once the document changed.
    std::optional<app::MergePlan> plan;
  };
  std::optional<MergeSide> merge;

  /// Playbacks and explorers, by handle number (never reused).
  std::uint64_t nextHandle = 1;
  std::map<std::uint64_t, app::PlaybackSampler> playbacks;
  std::map<std::uint64_t, app::AssemblyExplorer> assemblyExplorers;
  std::map<std::uint64_t, app::MovementExplorer> movementExplorers;
  /// An assembly explorer whose matrix is being built on a thread of its
  /// own (explore.openAssembly; cleanup item 18.1): its handle is given
  /// out, the poll tells explore.preparing while it builds and explore.ready
  /// when it has ended, and moves it to assemblyExplorers then.
  struct ExplorerBuild {
    std::unique_ptr<app::AssemblyExplorerBuild> build;
    /// When explore.preparing was last told (its start, at first).
    std::chrono::steady_clock::time_point toldAt;
  };
  std::map<std::uint64_t, ExplorerBuild> explorerBuilds;
  /// Builds that were stopped (explore.close, a new document) and have not
  /// ended yet: nobody waits for them; the poll lets each go once it has
  /// ended, and the engine's end waits for the rest.
  std::vector<std::unique_ptr<app::AssemblyExplorerBuild>> stoppedBuilds;
  /// Stops the build of `handle` and gives up its handle; false when no
  /// build has it.
  bool stopExplorerBuild(std::uint64_t handle);
  /// The drawing meshes shape.mesh and playback.mesh made, by content
  /// (mesh_cache.h); emptied with the document (replaceDocument).
  MeshCache meshes;
  /// solution.page's last order of each problem (methods_solution.cpp);
  /// dropped with the document and with a problem that is gone.
  std::map<app::Id, PageOrder> pageOrders;
  /// What a comparison of a problem's saved solutions (solution.swaps) was
  /// asked for, and the list it was made on.
  struct SwapsAsked {
    unsigned int limit = 2;
    /// solution.page's sort: -1 the list's order.
    int by = -1;
    bool descending = false;
    /// The document's revision and the problem's solutionsVersion().
    std::uint64_t revision = 0;
    std::uint64_t version = 0;
    bool operator==(const SwapsAsked&) const = default;
  };
  /// A comparison run as a job (a long list): the poll tells
  /// solution.swapsProgress while it runs and solution.swapsEnded with its
  /// groups when it has ended. One a problem.
  struct SwapJob {
    SwapsAsked asked;
    std::unique_ptr<app::SwapSearch> search;
    /// When solution.swapsProgress was last told (its start, at first).
    std::chrono::steady_clock::time_point toldAt;
  };
  std::map<app::Id, SwapJob> swapJobs;
  /// Comparisons that were stopped and have not ended yet, as
  /// stoppedBuilds.
  std::vector<std::unique_ptr<app::SwapSearch>> stoppedSwaps;
  /// Stops the job of `problem` and queues its solution.swapsEnded,
  /// stopped; false when no job of it runs.
  bool stopSwapJob(app::Id problem);
  /// The groups the last comparison of each problem found, with what it
  /// was asked: solution.delete's swaps2 and swaps3 take them while that
  /// is still the list (SwapsAsked equal), so a long list is not compared
  /// twice. Dropped with the document and with a problem that is gone.
  struct SwapsKept {
    SwapsAsked asked;
    app::SwapGroups groups;
  };
  std::map<app::Id, SwapsKept> swapsKept;

  bool shutdown = false;
  /// For the app's e2e tests of its Saving dialog (D.7): the least time a
  /// sliding pause's flush takes (sliding::SlideSettings::flushPaceMs),
  /// from SHAPELOGIC_TEST_SLIDE_FLUSH_MS as the engine starts; 0 without.
  std::uint32_t testFlushPaceMs = 0;
  /// For the app's e2e tests of the Pause question (D.8): a sliding pause
  /// keeps nothing of the move it cuts short
  /// (sliding::SlideSettings::keepNothing), from
  /// SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING (1) as the engine starts.
  bool testKeepNothing = false;
  /// The request being run is a notification: it gets no reply, so it
  /// may not produce a frame either (nothing would refer to it).
  bool inNotification = false;
  /// Events to send after the reply of the request being run (a new
  /// document's farewell to the old one's work).
  std::vector<std::pair<std::string, Json>> queuedEvents;

  /// What the events last told of a problem's background work.
  struct Watch {
    SolveState state = SolveState::Idle;
    /// A run was started since the last poll: its state is told even if
    /// it is the one told before (a short run can start and end between
    /// two polls).
    bool launched = false;
    std::chrono::steady_clock::time_point progressAt{};
    /// The problem's solutionsVersion() last told by solve.solutionsAdded.
    std::uint64_t solutionsVersion = 0;
    bool analysing = false;
    std::chrono::steady_clock::time_point analyseAt{};
    unsigned int analysed = 0;
    /// A fit of the tray's placements (tray.fitPlacements) is reported.
    bool fitting = false;
    std::chrono::steady_clock::time_point fitAt{};
    /// A try of the tray's other tilts is reported: the one tray.tiltsStart
    /// started, or the one the document started as the solve finished.
    bool tilting = false;
    std::chrono::steady_clock::time_point tiltsAt{};
    /// solve.preview is on: the poll sends a picture of the search with
    /// each solve.progress.
    bool preview = false;
  };
  std::map<app::Id, Watch> watches;
  /// The revision document.changed last told.
  std::uint64_t announced = 0;
  /// The options the solve.start, solve.prepare or solve.continue being
  /// run launched its solve with (a Continue without options goes on with
  /// the paused solve's): set once it succeeds, taken by its log line.
  std::optional<SolveOptions> launchedWith;

  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
  [[nodiscard]] app::Document& document() { return *doc; }
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
  [[nodiscard]] const app::Document& document() const { return *doc; }
  /// The revision clients see: the document's, counted on from the
  /// documents before it, so that it never goes back.
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the engine always holds a document
  [[nodiscard]] std::uint64_t revision() const { return revisionBase_ + doc->revision(); }
  /// The open document's first revision: every revision before it was
  /// another document's (a rescue copy is refused for one of those).
  [[nodiscard]] std::uint64_t documentSince() const { return revisionBase_; }
  /// {revision}: the result of a mutating method.
  [[nodiscard]] Json changed() const { return Json{{"revision", revision()}}; }
  /// Replaces the document; drops the handles, the other file of a merge
  /// and its list, the meshes kept, the comparisons of solutions and their
  /// groups, and what the events told, after queueing a last solve.state
  /// idle, solution.analyseEnded, tray.fitEnded, tray.tiltsEnded and
  /// solution.swapsEnded for the old document's problems whose work the
  /// events were reporting.
  void replaceDocument(app::Document d, std::optional<std::filesystem::path> from);
  /// Sends a frame now (before the reply) and describes it. Throws
  /// (std::runtime_error) inside a notification: no reply would refer to
  /// the frame.
  Json sendFrame(const FrameBuilder& frame);
  /// Sends the queued events.
  void flushEvents();
  /// A new handle number.
  std::uint64_t newHandle() { return nextHandle++; }

 private:
  std::uint64_t revisionBase_ = 0;
};

// The methods of each area (methods_*.cpp).
void addEngineMethods(MethodTable& t);
void addDocumentMethods(MethodTable& t);
void addShapeMethods(MethodTable& t);
void addColorMethods(MethodTable& t);
void addProblemMethods(MethodTable& t);
void addSolveMethods(MethodTable& t);
void addSolutionMethods(MethodTable& t);
void addPlaybackMethods(MethodTable& t);
void addExploreMethods(MethodTable& t);
void addSlidingMethods(MethodTable& t);
void addStackingMethods(MethodTable& t);
void addExportMethods(MethodTable& t);
void addTrayMethods(MethodTable& t);
void addMergeMethods(MethodTable& t);

/// Sends the events of the background work: solves, analyses, fits of a
/// tray's placements, assembly explorers being prepared, and
/// document.changed when the document changed without a request
/// (events.cpp).
/// What has ended is taken in first (Document::poll) and announced last, so
/// each run's last solve.state and each analysis's analyseEnded come before
/// the document.changed of their results (decision 0012). `between` runs
/// after the taking in and before the telling (a test makes work end there).
void pollEvents(State& s, std::chrono::steady_clock::time_point now,
                const std::function<void()>& between = {});
/// document.changed, when the revision moved since it was last told.
void announceChange(State& s);

/// The engine.
class Engine {
 public:
  /// Writes messages and frames to `out`, logs to `log`.
  Engine(std::ostream& out, std::ostream& log);

  /// Runs one request line: its reply (unless a notification) and the
  /// events it caused.
  void handleLine(std::string_view line);
  /// Sends the events of the background work.
  void poll();
  /// A solve, an analysis, an explorer's build or a comparison of
  /// solutions is active: poll often.
  [[nodiscard]] bool busy() const;
  /// engine.shutdown was called.
  [[nodiscard]] bool stopped() const { return state_.shutdown; }
  /// Reads requests from `in` until it ends, engine.shutdown, or a write
  /// the output refused (its reader is gone); returns true when the input
  /// ended. After a shutdown or a refused write the thread reading `in`
  /// may still be blocked on it: `in` must then outlive the process
  /// (stdin). An exception outside a method's handler (a broken invariant
  /// in a poll or after a reply) is written to the log, once while it
  /// repeats, and the loop goes on. At its end every solve under way is
  /// paused and told as it stops, until none is active (windDown, D.7);
  /// then the caller lets the engine go, which ends the document.
  bool run(std::istream& in);

  [[nodiscard]] State& state() { return state_; }
  /// Runs `hook` inside every poll, after the ended work is taken in and
  /// before it is told (pollEvents' `between`): a test makes work end, or
  /// an invariant break, there.
  void setPollHook(std::function<void()> hook) { pollHook_ = std::move(hook); }

  /// The longest request line read (64 MiB): the reader stops keeping a
  /// longer one and it is answered -32600 once its newline arrives.
  static constexpr std::size_t kMaxLine = std::size_t{64} << 20;
  /// The deepest nesting of a request's JSON; deeper lines are -32600.
  static constexpr int kMaxDepth = 64;
  /// The reader thread waits when this many lines (or bytes of lines) are
  /// queued and not yet run: a client that floods requests is held back
  /// instead of growing the engine's memory.
  static constexpr std::size_t kMaxQueuedLines = 1000;
  static constexpr std::size_t kMaxQueuedBytes = std::size_t{64} << 20;

 private:
  /// Runs `f`; an exception it throws is logged (failedOutside), not
  /// passed on. False when it threw.
  template <class F>
  bool guarded(std::string_view where, F&& f);
  /// The log's line for an exception no reply can carry.
  void failedOutside(std::string_view where, const char* what);
  /// run()'s end: the solves under way paused, their events told until
  /// none is active, while the output is read.
  void windDown();

  Output out_;
  std::ostream& log_;
  MethodTable methods_;
  State state_;
  std::function<void()> pollHook_;
  /// The last line failedOutside wrote.
  std::string lastFailure_;
};

}  // namespace sl::engine
