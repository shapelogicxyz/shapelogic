// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// What the tests of a merge of two puzzle files share (app/merge.h): the
// list of two documents, its items by section and part, its text for a
// failure's message.

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sl::test {

using app::CellEdit;
using app::CellTool;
using app::Document;
using app::Id;
using app::MergeChoice;
using app::MergeChoices;
using app::MergeItem;
using app::MergePlan;
using app::MergePreview;
using app::MergeSection;
using app::MergeStatus;

inline constexpr const char* kOther = "Bob.xmpuzzle";

inline Document openBytes(const std::string& bytes) {
  Result<Document> d = Document::openBytes(bytes);
  REQUIRE(d.has_value());
  return std::move(*d);
}

inline std::string bytesOf(const Document& d) { return d.saveBytes().value(); }

inline MergePlan planOf(const Document& a, const Document& b) {
  Result<MergePlan> plan = app::mergePlan(a, b, kOther);
  REQUIRE(plan.has_value());
  REQUIRE_FALSE(plan->refusal.has_value());
  REQUIRE(plan->data.size() == plan->items.size());
  for (std::size_t k = 0; k < plan->items.size(); k++) {
    REQUIRE(plan->items[k].key == k);
  }
  return std::move(*plan);
}

inline MergePreview previewOf(const MergePlan& plan, const MergeChoices& choices = {}) {
  Result<MergePreview> preview = app::mergePreview(plan, choices);
  REQUIRE(preview.has_value());
  return std::move(*preview);
}

// The plan as text, an item a line: its key, section and status, its
// subject, its detail, its choices (the default starred), its needs, its
// parent and its warnings.
inline std::string planText(const MergePlan& plan) {
  if (plan.refusal) {
    return "refused: " + *plan.refusal + "\n";
  }
  std::string out;
  for (const MergeItem& item : plan.items) {
    out += std::to_string(item.key) + " " + std::string(toString(item.section)) + " " +
           std::string(toString(item.status)) + " | " + item.subject + " | " + item.detail;
    if (!item.choices.empty()) {
      out += " |";
      for (const MergeChoice c : item.choices) {
        out += " " + std::string(toString(c)) + (c == item.choice ? "*" : "");
      }
    }
    if (!item.needs.empty()) {
      out += " | needs";
      for (const std::uint32_t n : item.needs) {
        out += " " + std::to_string(n);
      }
    }
    if (item.parent) {
      out += " | of " + std::to_string(*item.parent);
    }
    for (const std::string& w : item.warnings) {
      out += " | ! " + w;
    }
    out += "\n";
  }
  return out;
}

// The item of a section with this subject (the first), or of a part by its
// ids.
inline const MergeItem& item(const MergePlan& plan, MergeSection section, std::string_view subject) {
  for (const MergeItem& it : plan.items) {
    if (it.section == section && it.subject == subject) {
      return it;
    }
  }
  FAIL("no " << toString(section) << " item " << subject << " in\n" << planText(plan));
  return plan.items.front();
}

inline const MergeItem& itemOfA(const MergePlan& plan, MergeSection section, Id a) {
  for (const MergeItem& it : plan.items) {
    if (it.section == section && it.a == a) {
      return it;
    }
  }
  FAIL("no " << toString(section) << " item of A's " << a << " in\n" << planText(plan));
  return plan.items.front();
}

inline const MergeItem& itemOfB(const MergePlan& plan, MergeSection section, Id b) {
  for (const MergeItem& it : plan.items) {
    if (it.section == section && it.b == b) {
      return it;
    }
  }
  FAIL("no " << toString(section) << " item of B's " << b << " in\n" << planText(plan));
  return plan.items.front();
}

inline std::size_t count(const MergePlan& plan, MergeSection section, MergeStatus status) {
  return static_cast<std::size_t>(
      std::count_if(plan.items.begin(), plan.items.end(), [&](const MergeItem& it) {
        return it.section == section && it.status == status;
      }));
}

inline bool allEqual(const MergePlan& plan) {
  return std::all_of(plan.items.begin(), plan.items.end(), [](const MergeItem& it) {
    return it.status == MergeStatus::Equal && it.choices.empty() && it.needs.empty();
  });
}

// Fills the first `n` empty cells of a shape.
inline void fillEmpty(Document& d, Id shape, unsigned int n) {
  const Voxel& v = d.puzzle().getShape(d.shapeIndex(shape).value());
  std::vector<CellEdit> cells;
  for (unsigned int i = 0; i < v.getXYZ() && cells.size() < n; i++) {
    if (v.isEmpty(i)) {
      unsigned int x = 0;
      unsigned int y = 0;
      unsigned int z = 0;
      REQUIRE(v.indexToXYZ(i, &x, &y, &z));
      cells.push_back({static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)});
    }
  }
  REQUIRE(cells.size() == n);
  REQUIRE(d.editCells(shape, CellTool::Fixed, 0, 0, cells).value() == n);
}

inline PlayGame game(const std::string& text, std::int64_t moves) { return PlayGame{text, moves, moves}; }

}  // namespace sl::test
