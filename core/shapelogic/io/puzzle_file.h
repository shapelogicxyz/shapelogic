// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Reading and writing .xmpuzzle files: gzip-compressed XML (plain XML is
/// read too). The reader accepts what the original accepts and keeps what
/// it does not model (decisions 0006 and 0008); the writer produces the
/// original's element order and layout.
/// Ported from the load and save functions of src/lib/puzzle.cpp,
/// problem.cpp, solution.cpp, assembly.cpp, disassembly.cpp, voxel.cpp and
/// gridtype.cpp.

#include "shapelogic/base/error.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/xml_element.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace sl::io {

/// A puzzle from its <puzzle> element. Errors are ParseError, with the line
/// of the offending element. A file is untrusted: no reader here throws,
/// whatever the file holds (a number that breaks an invariant of the model
/// or asks for more memory than there is ends as a ParseError, "the file
/// could not be read: ...").
[[nodiscard]] Result<Puzzle> readPuzzle(const XmlElement& root);

/// A puzzle from XML text.
[[nodiscard]] Result<Puzzle> parsePuzzle(std::string_view xml);

/// A puzzle from a file, gzip-compressed or plain. A missing or unreadable
/// file is an IoError; everything else wrong with it a ParseError.
[[nodiscard]] Result<Puzzle> loadPuzzle(const std::filesystem::path& path);

/// Each problem's game to write in place of the problem's own
/// (Problem::getPlayState), by the problem's place; null for none. The
/// document's live games go so into the file without a Problem written
/// beside a run (app::Document::setPlayState).
using PlayGames = std::vector<const PlayGame*>;

/// The puzzle as XML text, in the original's layout; with `games`, one
/// for each problem, those are the problems' <play>.
[[nodiscard]] std::string writePuzzle(const Puzzle& puzzle, const PlayGames* games = nullptr);

/// Saves the puzzle gzip-compressed, as the original does; `games` as for
/// writePuzzle.
[[nodiscard]] Result<void> savePuzzle(const Puzzle& puzzle, const std::filesystem::path& path,
                                      const PlayGames* games = nullptr);

}  // namespace sl::io
