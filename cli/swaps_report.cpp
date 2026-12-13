// SPDX-License-Identifier: GPL-3.0-or-later
#include "swaps_report.h"

#include "merge_report.h"

#include "shapelogic/app/list_words.h"

#include <cstddef>
#include <string>
#include <vector>

namespace sl::cli {

namespace {

// A solution as the Details number it: its place in the list, from 1.
std::string numbered(unsigned int solution) { return "#" + std::to_string(solution + 1); }

// The shape a piece of the problem is.
unsigned int shapeOfPiece(const Problem& problem, unsigned int piece) {
  return problem.getShapeIdOfPart(problem.getPartIdToPieceId(piece));
}

// "A", "A and B", "A, B and C".
std::string listed(const std::vector<std::string>& names) {
  std::string out;
  for (std::size_t i = 0; i < names.size(); i++) {
    out += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + names[i];
  }
  return out;
}

std::string plural(std::size_t n, const char* one, const char* many) {
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

}  // namespace

std::string swapReason(const Puzzle& puzzle, const Problem& problem, const app::SwapLink& link) {
  std::string out = numbered(link.solution) + ": " + numbered(link.like);
  const char* seen = link.mirrored ? "mirrored" : link.turn != 0 ? "turned" : nullptr;
  if (link.pieces.empty()) {
    // (a copy as it is cannot be saved twice; said plainly if it ever is)
    return seen != nullptr ? out + " " + seen : out + ", the same";
  }
  if (seen != nullptr) {
    out += std::string(" ") + seen + ",";
  }
  std::vector<std::string> names;
  for (const unsigned int piece : link.pieces) {
    const unsigned int shape = shapeOfPiece(problem, piece);
    const std::string& name = puzzle.getShape(shape).getName();
    names.push_back(name.empty() ? app::words::shapeLabel(puzzle, shape) : name);
  }
  const char* how = names.size() == 1 ? "moved" : names.size() == 2 ? "swapped" : "rearranged";
  return out + " with " + listed(names) + " " + how;
}

std::string swapsReportText(const Puzzle& puzzle, const Problem& problem,
                            const app::SwapGroups& found, unsigned int limit) {
  const unsigned int total = problem.getNumberOfSavedSolutions();
  const char* swap = limit == 2 ? "a swap of 2 similar pieces" : "a swap of 2 or 3 similar pieces";
  if (found.removed.empty()) {
    return "No swapped solutions: no two of the " + plural(total, "saved solution", "saved solutions") +
           " differ only by " + swap + ".\n";
  }
  std::string out = plural(total, "solution", "solutions") + " form " +
                    plural(found.groups.size(), "group", "groups") +
                    " of solutions that differ only by " + swap +
                    ". The first solution of each group in the list stays; " +
                    plural(found.removed.size(), "solution goes", "solutions go") + ".\n";
  out += "Groups:\n";
  for (const std::vector<unsigned int>& group : found.groups) {
    out += ' ';
    for (const unsigned int s : group) {
      out += " " + numbered(s);
    }
    out += '\n';
  }
  out += "Removed:\n";
  for (const app::SwapLink& link : found.removed) {
    out += "  " + swapReason(puzzle, problem, link) + "\n";
  }
  return out;
}

std::string swapsReportJson(const Puzzle& puzzle, const Problem& problem,
                            const app::SwapGroups& found) {
  const auto id = [&problem](unsigned int s) {
    return "\"sol" + std::to_string(problem.getSavedSolution(s).getId()) + "\"";
  };
  std::string out = "{\"solutionsVersion\":" + std::to_string(problem.solutionsVersion()) +
                    ",\"total\":" + std::to_string(problem.getNumberOfSavedSolutions()) +
                    ",\"remove\":" + std::to_string(found.removed.size()) + ",\"groups\":[";
  for (std::size_t g = 0; g < found.groups.size(); g++) {
    out += g == 0 ? "[" : ",[";
    for (std::size_t i = 0; i < found.groups[g].size(); i++) {
      out += (i == 0 ? "" : ",") + id(found.groups[g][i]);
    }
    out += ']';
  }
  out += "],\"removed\":[";
  for (std::size_t r = 0; r < found.removed.size(); r++) {
    const app::SwapLink& link = found.removed[r];
    out += std::string(r == 0 ? "" : ",") + "{\"solution\":" + id(link.solution) +
           ",\"like\":" + id(link.like) + ",\"mirrored\":" + (link.mirrored ? "true" : "false") +
           ",\"turned\":" + (link.turn != 0 && !link.mirrored ? "true" : "false") + ",\"pieces\":[";
    for (std::size_t i = 0; i < link.pieces.size(); i++) {
      const unsigned int shape = shapeOfPiece(problem, link.pieces[i]);
      out += std::string(i == 0 ? "" : ",") +
             "{\"label\":" + jsonString(app::words::shapeLabel(puzzle, shape)) +
             ",\"name\":" + jsonString(puzzle.getShape(shape).getName()) + "}";
    }
    out += "]}";
  }
  return out + "]}\n";
}

}  // namespace sl::cli
