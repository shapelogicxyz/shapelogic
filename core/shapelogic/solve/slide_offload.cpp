// SPDX-License-Identifier: GPL-3.0-or-later
// Moving a slide search's old levels to the offload folder (decision 0050):
// the copy of one file, and the thread that makes the copies.
#include "shapelogic/solve/slide_offload.h"

#include "shapelogic/base/system.h"
#include "shapelogic/io/gzip_file.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <system_error>
#include <utility>

#ifdef _WIN32
#include <io.h>
#endif

namespace sl::sliding::detail {

namespace {

// What a copy reads and writes at a time.
constexpr std::size_t kCopyPiece = std::size_t{8} << 20;
// The bytes at a file's end that the copy checks: a level file's signature.
constexpr std::size_t kTailBytes = 8;

struct FileCloser {
  void operator()(std::FILE* f) const {
    if (f != nullptr) {
      // the FILE is owned by the unique_ptr this closes it for:
      // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
      std::fclose(f);
    }
  }
};
using FilePtr = std::unique_ptr<std::FILE, FileCloser>;

FilePtr openFile(const std::filesystem::path& p, const char* mode) {
  // the FILE is owned by the unique_ptr this hands it to:
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
  return FilePtr(std::fopen(p.string().c_str(), mode));
}

// The system's words for the last error, after a colon; empty when none.
std::string systemWords() {
  const int e = errno;
  return e != 0 ? ": " + std::generic_category().message(e) : std::string();
}

// The last kTailBytes of a file; empty when they cannot be read.
std::string tailOf(const std::filesystem::path& p, std::uint64_t size) {
  if (size < kTailBytes) {
    return "";
  }
  FilePtr f = openFile(p, "rb");
  std::array<char, kTailBytes> b{};
  // (a level file is far below 2^63 bytes: the offset fits a long long)
  if (!f || std::fseek(f.get(), static_cast<long>(size - kTailBytes), SEEK_SET) != 0 ||
      std::fread(b.data(), 1, b.size(), f.get()) != b.size()) {
    return "";
  }
  return {b.data(), b.size()};
}

}  // namespace

bool isOffloadName(std::string_view name) {
  if (name.ends_with(kPartialSuffix)) {
    name.remove_suffix(kPartialSuffix.size());
  }
  constexpr std::string_view kKeys = ".keys";
  if (!name.ends_with(kKeys) || name.size() <= kKeys.size()) {
    return false;
  }
  name.remove_suffix(kKeys.size());
  return std::ranges::all_of(name, [](char c) { return c >= '0' && c <= '9'; });
}

Result<std::uint64_t> offloadCopy(const std::filesystem::path& from,
                                  const std::filesystem::path& to, std::uint64_t bytesPerSecond,
                                  const std::atomic<bool>& stop) {
  std::filesystem::path partial = to;
  partial += std::string(kPartialSuffix);
  std::error_code ec;
  const auto fail = [&](Errc code, const std::string& why) -> Result<std::uint64_t> {
    std::error_code ignored;
    std::filesystem::remove(partial, ignored);
    return sl::fail(code, why);
  };
  const std::uint64_t size = std::filesystem::file_size(from, ec);
  if (ec) {
    return fail(Errc::IoError, from.string() + " could not be read: " + ec.message());
  }
  errno = 0;
  FilePtr in = openFile(from, "rb");
  if (!in) {
    return fail(Errc::IoError, from.string() + " could not be read" + systemWords());
  }
  errno = 0;
  FilePtr out = openFile(partial, "wb");
  if (!out) {
    return fail(Errc::IoError, partial.string() + " could not be written" + systemWords());
  }
  std::vector<char> piece(kCopyPiece);
  std::uint64_t copied = 0;
  const auto began = std::chrono::steady_clock::now();
  for (;;) {
    if (stop.load(std::memory_order_relaxed)) {
      out.reset();
      return fail(Errc::InvalidState, "the copy was stopped");
    }
    errno = 0;
    const std::size_t n = std::fread(piece.data(), 1, piece.size(), in.get());
    if (n == 0) {
      if (std::ferror(in.get()) != 0) {
        out.reset();
        return fail(Errc::IoError, from.string() + " could not be read" + systemWords());
      }
      break;
    }
    errno = 0;
    if (std::fwrite(piece.data(), 1, n, out.get()) != n) {
      const std::string why = systemWords();
      out.reset();
      return fail(Errc::IoError, partial.string() + " could not be written" + why);
    }
    copied += n;
    // held to the rate asked for: the copy waits until its bytes are due,
    // in steps short enough that a stop is heard
    if (bytesPerSecond != 0) {
      const auto due = began + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                   std::chrono::duration<double>(static_cast<double>(copied) /
                                                                 static_cast<double>(bytesPerSecond)));
      while (std::chrono::steady_clock::now() < due && !stop.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(
            due - std::chrono::steady_clock::now(), std::chrono::milliseconds(50)));
      }
    }
  }
  in.reset();
  errno = 0;
  bool ok = std::fflush(out.get()) == 0 && std::ferror(out.get()) == 0;
#ifdef _WIN32
  const int fd = _fileno(out.get());
#else
  const int fd = fileno(out.get());
#endif
  // to the medium before the copy takes the file's place: the state that
  // names it is synced in full after (writeState)
  ok = ok && io::syncDescriptor(fd, io::Sync::Plain);
  // the FILE is owned by out, released here to close it once, checked
  // (some file systems, network shares among them, report a lost write
  // only then):
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
  ok = std::fclose(out.release()) == 0 && ok;
  if (!ok) {
    return fail(Errc::IoError, partial.string() + " could not be written" + systemWords());
  }
  // the copy as it is on the other disk: its size, and the signature at its end
  const std::uint64_t written = std::filesystem::file_size(partial, ec);
  if (ec || written != size || copied != size) {
    return fail(Errc::IoError, partial.string() + " is not a whole copy of " + from.string() +
                                   " (" + std::to_string(ec ? 0 : written) + " of " +
                                   std::to_string(size) + " bytes)");
  }
  const std::string tail = tailOf(from, size);
  if (tail.empty() || tailOf(partial, size) != tail) {
    return fail(Errc::IoError,
                partial.string() + " does not end as " + from.string() + " does");
  }
  std::filesystem::remove(to, ec);
  std::filesystem::rename(partial, to, ec);
  if (ec) {
    return fail(Errc::IoError,
                partial.string() + " could not take the name " + to.string() + ": " + ec.message());
  }
  return size;
}

OffloadMover::OffloadMover(std::uint64_t bytesPerSecond, bool onlyWhenWaited)
    : rate_(bytesPerSecond), onlyWhenWaited_(onlyWhenWaited) {}

OffloadMover::~OffloadMover() {
  {
    const std::lock_guard<std::mutex> lock(m_);
    quit_ = true;
    queue_.clear();
  }
  stopCopy_.store(true);
  cv_.notify_all();
  if (thread_.joinable()) {
    thread_.join();
  }
}

void OffloadMover::add(Job job) {
  {
    const std::lock_guard<std::mutex> lock(m_);
    pending_++;
    pendingBytes_ += job.bytes;
    queue_.push_back(std::move(job));
    if (!thread_.joinable()) {
      thread_ = std::thread([this] { main(); });
    }
  }
  cv_.notify_all();
}

void OffloadMover::remove(std::filesystem::path file) {
  {
    const std::lock_guard<std::mutex> lock(m_);
    removes_.push_back(std::move(file));
    if (!thread_.joinable()) {
      thread_ = std::thread([this] { main(); });
    }
  }
  cv_.notify_all();
}

void OffloadMover::drainRemoves() {
  std::unique_lock<std::mutex> lock(m_);
  cv_.wait(lock, [this] { return quit_ || (removes_.empty() && !removing_); });
}

std::vector<OffloadMover::Done> OffloadMover::take() {
  const std::lock_guard<std::mutex> lock(m_);
  std::vector<Done> out = std::move(done_);
  done_.clear();
  for (const Done& d : out) {
    pending_--;
    pendingBytes_ -= std::min(pendingBytes_, d.bytes);
  }
  return out;
}

std::size_t OffloadMover::pending() const {
  const std::lock_guard<std::mutex> lock(m_);
  return pending_;
}

std::uint64_t OffloadMover::pendingBytes() const {
  const std::lock_guard<std::mutex> lock(m_);
  return pendingBytes_;
}

bool OffloadMover::waitDone(const StopToken& stop) {
  std::unique_lock<std::mutex> lock(m_);
  for (;;) {
    if (!done_.empty()) {
      return true;
    }
    if (queue_.empty() && !running_) {
      return false;
    }
    if (stop.stopRequested()) {
      return false;
    }
    waiting_++;
    if (onlyWhenWaited_) {
      // the thread may begin a copy now
      cv_.notify_all();
    }
    cv_.wait_for(lock, std::chrono::milliseconds(100));
    waiting_--;
  }
}

void OffloadMover::cancel() {
  std::unique_lock<std::mutex> lock(m_);
  // the jobs not begun are no longer pending
  for (const Job& j : queue_) {
    pending_--;
    pendingBytes_ -= std::min(pendingBytes_, j.bytes);
  }
  queue_.clear();
  stopCopy_.store(true);
  cv_.notify_all();
  cv_.wait(lock, [this] { return !running_; });
  stopCopy_.store(false);
}

std::optional<std::uint64_t> OffloadMover::lastFree() const {
  const std::uint64_t v = lastFree_.load(std::memory_order_relaxed);
  return v == kUnknownFree ? std::nullopt : std::optional<std::uint64_t>(v);
}

void OffloadMover::main() {
  std::unique_lock<std::mutex> lock(m_);
  for (;;) {
    cv_.wait(lock, [this] {
      return quit_ || !removes_.empty() ||
             (!queue_.empty() && (!onlyWhenWaited_ || waiting_ > 0));
    });
    if (quit_) {
      return;
    }
    if (!removes_.empty()) {
      // deletes first: they give room back, and take no time of the link
      const std::filesystem::path file = std::move(removes_.front());
      removes_.pop_front();
      removing_ = true;
      lock.unlock();
      std::error_code ec;
      std::filesystem::remove(file, ec);
      lock.lock();
      removing_ = false;
      cv_.notify_all();
      continue;
    }
    Job job = std::move(queue_.front());
    queue_.pop_front();
    running_ = true;
    lock.unlock();
    const auto began = std::chrono::steady_clock::now();
    const Result<std::uint64_t> copied = offloadCopy(job.from, job.to, rate_, stopCopy_);
    Done d;
    d.id = job.id;
    d.bytes = job.bytes;
    d.took = std::chrono::steady_clock::now() - began;
    // the room left there, read here: a share that hangs holds up this thread alone
    const std::optional<std::uint64_t> free = availableDiskBytes(job.to.parent_path());
    lastFree_.store(free.value_or(kUnknownFree), std::memory_order_relaxed);
    lock.lock();
    running_ = false;
    if (copied) {
      done_.push_back(std::move(d));
    } else if (copied.error().code != Errc::InvalidState) {
      d.error = copied.error().message;
      done_.push_back(std::move(d));
    } else {
      // stopped (cancel): no longer pending, nothing to take
      pending_--;
      pendingBytes_ -= std::min(pendingBytes_, job.bytes);
    }
    cv_.notify_all();
  }
}

}  // namespace sl::sliding::detail
