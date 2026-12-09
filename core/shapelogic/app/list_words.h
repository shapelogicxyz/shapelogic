// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The words the engine's lists share: how a part is named ("Shape
/// “Heart”", "Board B1", "Problem P2") and how a count is told ("4,200
/// solutions"), for the list of changes since the save
/// (unsaved_changes.cpp) and the list of what differs between two puzzles
/// (merge.cpp), so that both name a part the same way. Internal to
/// shapelogic/app.

#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"

#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace sl::app::words {

inline constexpr std::string_view kOpenQuote = "\xE2\x80\x9C";   // “
inline constexpr std::string_view kCloseQuote = "\xE2\x80\x9D";  // ”

/// 4200 as "4,200".
inline std::string number(std::uint64_t n) {
  std::string digits = std::to_string(n);
  for (std::size_t at = digits.size(); at > 3; at -= 3) {
    digits.insert(at - 3, ",");
  }
  return digits;
}

/// "1 solution", "4,200 solutions".
inline std::string counted(std::uint64_t n, std::string_view one, std::string_view many = {}) {
  std::string out = number(n) + " ";
  if (n == 1) {
    return out + std::string(one);
  }
  return out + (many.empty() ? std::string(one) + "s" : std::string(many));
}

/// "cells", "cells and name", "cells, name and weight".
inline std::string joined(const std::vector<std::string>& words) {
  std::string out;
  for (std::size_t i = 0; i < words.size(); i++) {
    if (i != 0) {
      out += i + 1 == words.size() ? " and " : ", ";
    }
    out += words[i];
  }
  return out;
}

/// "340 KB", "1.2 MB".
inline std::string byteSize(std::uint64_t bytes) {
  if (bytes < 1024) {
    return counted(bytes, "byte");
  }
  if (bytes < 1024 * 1024) {
    return number((bytes + 512) / 1024) + " KB";
  }
  std::array<char, 32> buf{};
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): a number with one decimal
  std::snprintf(buf.data(), buf.size(), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  return buf.data();
}

/// A name in the lists' quotes: “Heart”.
inline std::string inQuotes(std::string_view name) {
  std::string out(kOpenQuote);
  out += name;
  out += kCloseQuote;
  return out;
}

/// "Shape “Heart”", or "Shape S3" for one without a name.
inline std::string subjectOf(std::string_view kind, std::string_view name, std::string_view label) {
  std::string out(kind);
  if (name.empty()) {
    if (!label.empty()) {
      out += ' ';
      out += label;
    }
    return out;
  }
  out += ' ';
  out += inQuotes(name);
  return out;
}

/// The label a shape has in the lists (Document::shapeLabelOf).
inline std::string shapeLabel(const Puzzle& puzzle, unsigned int index) {
  if (puzzle.tray()) {
    return index == 0 ? "B" : "S" + std::to_string(index);
  }
  return sliding::shapeLabel(puzzle, index);
}

/// Whether a shape is a board: a sliding puzzle's start/goal shape, a
/// tilted tray's board.
inline bool isBoard(const Puzzle& puzzle, unsigned int index) {
  if (puzzle.tray()) {
    return index == 0;
  }
  return sliding::isSliding(puzzle) && sliding::isStartGoalShape(&puzzle.getShape(index));
}

}  // namespace sl::app::words
