// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Moving a slide search's old levels to the offload folder (decision 0050;
/// internal to the slide search): offloadCopy copies one file there safely,
/// OffloadMover copies them on a thread of its own while the search goes
/// on, and the names of what a search keeps there. The level search
/// (slide_level_search.h) decides what goes, when a copy takes the place of
/// its file, and when the file it came from goes.

#include "shapelogic/base/error.h"
#include "shapelogic/base/stop.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace sl::sliding::detail {

/// What a file being copied to the offload folder is called until it is
/// whole and checked (its name with this added); one left by a crash is no
/// file of any saved search, and goes when the search is carried on.
inline constexpr std::string_view kPartialSuffix = ".partial";

/// What a reader of a window's level in the offload folder brings in at a
/// time, at the least (decision 0054): such a level is read in key order,
/// once a level, by each merge thread over its range, so pieces this large
/// make every read a sequential one over a network share, whose small
/// random reads cost a round trip each (19 ms over the user's NAS).
inline constexpr std::size_t kOffloadReadAhead = std::size_t{4} << 20;

/// Whether a name in a search's folder in the offload folder is one the
/// search writes there: a level file (`000123.keys`) or one being copied
/// (with kPartialSuffix). Nothing else there is ever deleted by the search.
[[nodiscard]] bool isOffloadName(std::string_view name);

/// Copies the level file `from` to `to` (in another folder, mostly on
/// another disk) through a file of its own, `to` with kPartialSuffix: the
/// bytes written and synced, then the copy's size and its last bytes (the
/// file's signature) checked against `from`'s, and only then the copy
/// renamed to `to`, replacing a file there. `from` is only read. With
/// `bytesPerSecond` (not 0) the copy is held to that rate. `stop`, set,
/// ends it. The bytes copied; or why not (Errc::IoError with the system's
/// words, Errc::InvalidState when stopped), the partial file removed.
Result<std::uint64_t> offloadCopy(const std::filesystem::path& from,
                                  const std::filesystem::path& to, std::uint64_t bytesPerSecond,
                                  const std::atomic<bool>& stop);

/// Copies files to the offload folder one after the other on a thread of
/// its own, started with the first, so that the search goes on meanwhile:
/// the copies wait on the other disk (a network share at 100 MB/s, while
/// the search's own disk takes GB/s), not on the cores the level search
/// keeps busy, so they are no work for its ThreadPool, which lends only
/// cores that are free. The search hands it jobs and takes what is done
/// (take), between two levels; it never touches the search's sets, only
/// paths. It also deletes files there (remove), before any copy: a window's
/// level that has left the window (decision 0054), whose file a network
/// share may take a while to let go of. Destroyed, it stops the copy under
/// way (its partial file goes) and drops the jobs left.
class OffloadMover {
 public:
  /// A file to copy, under the search's number for it.
  struct Job {
    std::uint64_t id = 0;
    std::filesystem::path from;
    std::filesystem::path to;
    std::uint64_t bytes = 0;
  };
  /// A job done: copied (error empty) or not, and how long it took.
  struct Done {
    std::uint64_t id = 0;
    std::uint64_t bytes = 0;
    std::string error;
    std::chrono::steady_clock::duration took{};
  };

  /// `bytesPerSecond`: SlideOffload's (0: as fast as they go).
  /// `onlyWhenWaited` (SlideOffload::pace's WhenWaited, a test switch): a
  /// copy begins only while waitDone waits.
  explicit OffloadMover(std::uint64_t bytesPerSecond, bool onlyWhenWaited = false);
  ~OffloadMover();
  OffloadMover(const OffloadMover&) = delete;
  OffloadMover& operator=(const OffloadMover&) = delete;

  /// Adds a job behind the others.
  void add(Job job);
  /// Deletes `file` on the mover's thread, before the copies waiting.
  void remove(std::filesystem::path file);
  /// Waits until every file handed to remove is deleted (or the delete
  /// failed: nothing is told of it).
  void drainRemoves();
  /// The jobs done since the last call, in the order they were done.
  [[nodiscard]] std::vector<Done> take();
  /// The jobs added and not yet taken back as done, and their bytes.
  [[nodiscard]] std::size_t pending() const;
  [[nodiscard]] std::uint64_t pendingBytes() const;
  /// Waits until a job is done that has not been taken yet: true then;
  /// false at once when no job is left to do, and when `stop` asks for a
  /// stop (heard every tenth of a second). A mover made onlyWhenWaited
  /// begins its copies meanwhile.
  bool waitDone(const StopToken& stop);
  /// Drops the jobs not begun and stops the one under way (its partial
  /// file removed); the jobs done before stay to be taken, and the deletes
  /// stay to be done. Waits until the copy under way has ended.
  void cancel();
  /// The space free in the folder the last copy went to, read by this
  /// thread after it (a network share that hangs holds it up, never the
  /// search); none before the first copy, or when it cannot be read.
  [[nodiscard]] std::optional<std::uint64_t> lastFree() const;

 private:
  void main();

  std::uint64_t rate_;
  bool onlyWhenWaited_;
  mutable std::mutex m_;
  std::condition_variable cv_;
  std::deque<Job> queue_;
  std::deque<std::filesystem::path> removes_;
  bool removing_ = false;
  std::vector<Done> done_;
  std::size_t pending_ = 0;
  std::uint64_t pendingBytes_ = 0;
  bool running_ = false;
  // the calls of waitDone waiting now (onlyWhenWaited_ copies only then)
  int waiting_ = 0;
  bool quit_ = false;
  std::atomic<bool> stopCopy_{false};
  // lastFree's bytes; kUnknownFree when none
  static constexpr std::uint64_t kUnknownFree = ~std::uint64_t{0};
  std::atomic<std::uint64_t> lastFree_{kUnknownFree};
  std::thread thread_;
};

}  // namespace sl::sliding::detail
