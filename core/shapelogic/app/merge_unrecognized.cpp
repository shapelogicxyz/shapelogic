// SPDX-License-Identifier: GPL-3.0-or-later
// The unrecognized data of a merge (merge_unrecognized.h).

#include "shapelogic/app/merge_unrecognized.h"

#include "shapelogic/app/list_words.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/io/puzzle_file.h"

#include <algorithm>
#include <optional>

namespace sl::app {

bool sameElement(const XmlElement& a, const XmlElement& b) {
  return a.name == b.name && a.attributes == b.attributes && a.text == b.text &&
         std::ranges::equal(a.children, b.children, sameElement);
}

namespace {

bool hasAttribute(const std::vector<XmlAttribute>& attributes, const std::string& name) {
  return std::ranges::any_of(attributes, [&](const XmlAttribute& a) { return a.name == name; });
}

bool hasElement(const PreservedXml& kept, const XmlElement& e) {
  return std::ranges::any_of(
      kept.children, [&](const PreservedXml::Child& c) { return sameElement(c.element, e); });
}

bool hasExtra(const ExtraAttributes& extras, const std::string& name) {
  return std::ranges::any_of(extras, [&](const auto& a) { return a.first == name; });
}

// The labels the unrecognized data's comments give, by place.
io::Unrecognized dataOf(const Puzzle& puzzle) {
  std::vector<std::string> shapes;
  shapes.reserve(puzzle.getNumberOfShapes());
  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    shapes.push_back(words::shapeLabel(puzzle, i));
  }
  std::vector<std::string> problems;
  problems.reserve(puzzle.getNumberOfProblems());
  for (unsigned int p = 0; p < puzzle.getNumberOfProblems(); p++) {
    problems.push_back(Document::problemLabel(p));
  }
  return io::unrecognizedData(puzzle, shapes, problems);
}

std::uint32_t piecesOf(const PreservedXml& kept) {
  return static_cast<std::uint32_t>(kept.attributes.size() + kept.children.size());
}

}  // namespace

PreservedXml unitedKept(PreservedXml first, const PreservedXml& second) {
  for (const XmlAttribute& a : second.attributes) {
    if (!hasAttribute(first.attributes, a.name)) {
      first.attributes.push_back(a);
    }
  }
  for (const PreservedXml::Child& c : second.children) {
    if (!hasElement(first, c.element)) {
      first.children.push_back(c);
    }
  }
  return first;
}

ExtraAttributes unitedExtras(ExtraAttributes first, const ExtraAttributes& second) {
  for (const auto& a : second) {
    if (!hasExtra(first, a.first)) {
      first.push_back(a);
    }
  }
  return first;
}

std::uint32_t freshPieces(const PreservedXml& first, const PreservedXml& second) {
  std::uint32_t n = 0;
  for (const XmlAttribute& a : second.attributes) {
    n += hasAttribute(first.attributes, a.name) ? 0 : 1;
  }
  for (const PreservedXml::Child& c : second.children) {
    n += hasElement(first, c.element) ? 0 : 1;
  }
  return n;
}

std::uint32_t freshPieces(const ExtraAttributes& first, const ExtraAttributes& second) {
  std::uint32_t n = 0;
  for (const auto& a : second) {
    n += hasExtra(first, a.first) ? 0 : 1;
  }
  return n;
}

void planUnrecognized(MergePlan& plan, const Puzzle& a, const Puzzle& b) {
  const io::Unrecognized ofA = dataOf(a);
  const io::Unrecognized ofB = dataOf(b);
  plan.unrecognizedA.pieces = ofA.pieces;
  plan.unrecognizedA.text = ofA.text;
  plan.unrecognizedB.pieces = ofB.pieces;
  plan.unrecognizedB.text = ofB.text;
  if (ofB.pieces == 0) {
    return;
  }
  std::vector<std::optional<std::uint32_t>>& fresh = plan.unrecognizedB.fresh;
  const auto bring = [&fresh](std::uint32_t n, std::optional<std::uint32_t> by) {
    fresh.insert(fresh.end(), n, by);
  };
  bring(freshPieces(a.preserved(), b.preserved()), std::nullopt);

  // the items of B's parts, by B's place
  std::vector<std::optional<std::uint32_t>> shapeItems(b.getNumberOfShapes());
  std::vector<std::optional<std::uint32_t>> problemItems(b.getNumberOfProblems());
  std::vector<std::optional<std::uint32_t>> solutionItems(b.getNumberOfProblems());
  for (const MergeItem& item : plan.items) {
    const unsigned int q = plan.data[item.key].placeB;
    if (q == kNoPlace) {
      continue;
    }
    if (item.section == MergeSection::Shapes && q < shapeItems.size()) {
      shapeItems[q] = item.key;
    } else if (item.section == MergeSection::Problems && q < problemItems.size()) {
      problemItems[q] = item.key;
    } else if (item.section == MergeSection::Solutions && q < solutionItems.size()) {
      solutionItems[q] = item.key;
    }
  }

  for (unsigned int j = 0; j < b.getNumberOfShapes(); j++) {
    const ExtraAttributes& theirs = b.getShape(j).getExtraAttributes();
    if (theirs.empty()) {
      continue;
    }
    const unsigned int i = j < plan.maps.shapes.size() ? plan.maps.shapes[j] : kNoPlace;
    if (i != kNoPlace && i < a.getNumberOfShapes()) {
      bring(freshPieces(a.getShape(i).getExtraAttributes(), theirs), std::nullopt);
    } else if (shapeItems[j]) {
      bring(static_cast<std::uint32_t>(theirs.size()), shapeItems[j]);
    }
  }

  for (unsigned int q = 0; q < b.getNumberOfProblems(); q++) {
    const Problem& B = b.getProblem(q);
    if (!problemItems[q]) {
      continue;
    }
    const MergeItem& item = plan.items[*problemItems[q]];
    const unsigned int p = plan.data[item.key].placeA;
    if (item.status == MergeStatus::OnlyB || p == kNoPlace || p >= a.getNumberOfProblems()) {
      // all of it comes with the problem
      std::uint32_t n = piecesOf(B.preserved());
      for (unsigned int s = 0; s < B.getNumberOfSavedSolutions(); s++) {
        n += piecesOf(B.getSavedSolution(s).preserved());
      }
      bring(n, item.key);
      continue;
    }
    bring(freshPieces(a.getProblem(p).preserved(), B.preserved()), std::nullopt);
    // a solution only B has comes with it where B's solutions are taken;
    // of one both have the copy kept keeps its own
    const auto keys = std::ranges::find_if(plan.solutionKeys, [&](const MergeSolutionKeys& k) {
      return solutionItems[q] && k.item == *solutionItems[q];
    });
    if (keys == plan.solutionKeys.end()) {
      continue;
    }
    std::optional<SolutionKeyer> keyer;
    for (unsigned int s = 0; s < B.getNumberOfSavedSolutions(); s++) {
      const Solution& solution = B.getSavedSolution(s);
      if (solution.preserved().empty()) {
        continue;
      }
      if (!keyer) {
        keyer.emplace(b, B, keys->symmetry);
      }
      if (!std::ranges::binary_search(keys->a, keyer->key(solution))) {
        bring(piecesOf(solution.preserved()), keys->item);
      }
    }
  }
}

}  // namespace sl::app
