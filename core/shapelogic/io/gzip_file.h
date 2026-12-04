// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Whole-file reading and writing through zlib: .xmpuzzle files are
/// gzip-compressed, and plain files are read as they are.
/// Replaces src/tools/gzstream.{h,cpp} (the original read through a stream
/// buffer; the format and compression level are the same).

#include "shapelogic/base/error.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <string>
#include <string_view>

namespace sl::io {

/// The most bytes a gzip stream may inflate to (256 MiB): a puzzle file is
/// a few MiB at most, and a small stream can inflate to gigabytes.
inline constexpr std::size_t kMaxInflatedBytes = std::size_t{256} << 20;

/// The contents of a file, decompressed when it is gzip data and as it is
/// otherwise: readPlainFile, then gunzipIfCompressed, the one inflate of
/// every reader. A missing or unreadable file is an IoError; an empty file
/// is an empty string; a file that is larger or inflates to more than
/// `maxBytes`, broken gzip data and a gzip stream cut short ("the file is
/// cut short") are ParseErrors.
[[nodiscard]] Result<std::string> readMaybeGzipFile(const std::filesystem::path& path,
                                                    std::size_t maxBytes = kMaxInflatedBytes);

/// The bytes of a file as they are, never decompressed (another
/// program's file, read as the original's std::ifstream read it). IoErrors
/// as readMaybeGzipFile; a file larger than `maxBytes` is a ParseError.
[[nodiscard]] Result<std::string> readPlainFile(const std::filesystem::path& path,
                                                std::size_t maxBytes = kMaxInflatedBytes);

/// How far a save pushes its file toward the disk before it replaces the
/// old one (cleanup item 4.1: a power cut after the rename could otherwise
/// leave an empty file in its place).
enum class Sync : std::uint8_t {
  /// To the medium: on macOS F_FULLFSYNC, which empties the drive's whole
  /// cache, so every file synced Plain before it is on the medium too.
  Full,
  /// Handed to the drive (fsync; on macOS the drive may still hold it in
  /// its cache): for files that a Full sync covers before anything names
  /// them (the levels of a saved search, before its state.bin).
  Plain,
};

/// Pushes what was written to an open file descriptor to the disk, as
/// `how` says; false when the system reports that it failed (a file system
/// or drive that cannot sync counts as synced). On Windows both kinds are
/// FlushFileBuffers, to the medium.
[[nodiscard]] bool syncDescriptor(int fd, Sync how);

/// Syncs the folder `dir`, so that a rename or a removal just made in it
/// lasts a power cut (POSIX; Windows has no such call, and NTFS logs
/// renames). Best effort: the change is already made, and some file systems
/// refuse to sync a folder.
void syncFolder(const std::filesystem::path& dir);

/// Writes `data` gzip-compressed (level 9, as the original), replacing the
/// file only once the new one is whole: it is written to `<file>.tmp` beside
/// the file `path` names (saveTarget), synced (Sync::Full) and renamed over
/// it, so a failed save leaves the old file. The temporary file is this
/// save's own: one already there is removed and the new one made
/// exclusively, never written through (a link left at that name would carry
/// the bytes to another file).
[[nodiscard]] Result<void> writeGzipFile(const std::filesystem::path& path, std::string_view data);

/// Writes `data` as it is, replacing the file the way writeGzipFile does
/// (through a temporary file of its own beside it, synced and renamed over
/// it once whole).
[[nodiscard]] Result<void> writeFileWhole(const std::filesystem::path& path, std::string_view data);

/// Writes a file through `write`, which gets a stream on the new file (it
/// may seek back to fill in what it learns later) and answers false on an
/// error of its own (a stream gone bad, say); the file is replaced the way
/// writeFileWhole replaces it, synced as `how` says. For files too large to
/// build in memory (a paused solve with its saved search) and for the
/// files of a saved search.
[[nodiscard]] Result<void> writeFileStreamed(const std::filesystem::path& path,
                                             const std::function<bool(std::ostream&)>& write,
                                             Sync how = Sync::Full);

/// The file a save to `path` replaces: `path` followed through its symbolic
/// links, so a link is written through, not replaced by a file (the file it
/// names would keep the old puzzle). IoError when that file exists and
/// cannot be written: renaming over a read-only file would replace it.
[[nodiscard]] Result<std::filesystem::path> saveTarget(const std::filesystem::path& path);

/// Renames a file just written over `target` (a saveTarget), giving it the
/// permissions of the file it replaces, and syncs the folder so that the
/// rename lasts (POSIX); removes the file when the rename fails.
[[nodiscard]] Result<void> replaceWith(const std::filesystem::path& written,
                                       const std::filesystem::path& target);

/// The fastest gzip level: for bytes compressed often and read back by
/// this program (the rescue copy), where level 9 costs ten times the time
/// for little less to send.
inline constexpr int kGzipFast = 1;

/// `data` gzip-compressed in memory: at level 9 as writeGzipFile writes
/// it, or at `level` (1 to 9).
[[nodiscard]] std::string gzipCompress(std::string_view data, int level = 9);

/// `data` decompressed when it is gzip data (it starts with the gzip
/// magic), as it is otherwise; ParseError for broken gzip data, for a
/// stream that ends before its end ("the file is cut short") and for data
/// that inflates to more than `maxBytes`. Several gzip streams one after
/// another give their contents one after another; other bytes after the
/// last stream are passed over.
[[nodiscard]] Result<std::string> gunzipIfCompressed(std::string_view data,
                                                     std::size_t maxBytes = kMaxInflatedBytes);

}  // namespace sl::io
