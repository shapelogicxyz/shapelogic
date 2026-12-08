// SPDX-License-Identifier: GPL-3.0-or-later
#include "merge_report.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace sl::cli {

namespace {

using app::MergeChoice;
using app::MergeItem;
using app::MergePlan;
using app::MergePreview;
using app::MergeSection;

// The heading of a section in the text.
std::string_view heading(MergeSection section) {
  switch (section) {
    case MergeSection::Shapes:
      return "Shapes";
    case MergeSection::Colors:
      return "Colors";
    case MergeSection::Pictures:
      return "Pictures";
    case MergeSection::Problems:
    case MergeSection::Solutions:
    case MergeSection::Games:
    case MergeSection::Settings:
    case MergeSection::PausedSolves:
      return "Problems";
    case MergeSection::Notes:
      return "Notes";
    case MergeSection::RodSets:
      return "Rod sets";
    case MergeSection::Other:
      break;
  }
  return "Other";
}

std::string padded(std::string_view text, std::size_t width) {
  std::string out(text);
  if (out.size() < width) {
    out.append(width - out.size(), ' ');
  }
  return out;
}

// ---- JSON ---------------------------------------------------------------------------

// A JSON string: quotes, backslashes and control characters escaped (UTF-8
// passes as it is).
std::string str(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') {
      out.push_back('\\');
      out.push_back(c);
    } else if (c == '\n') {
      out += "\\n";
    } else if (static_cast<unsigned char>(c) < 0x20) {
      char u[8];
      std::snprintf(u, sizeof(u), "\\u%04x", static_cast<unsigned int>(static_cast<unsigned char>(c)));
      out += u;
    } else {
      out.push_back(c);
    }
  }
  return out + "\"";
}

std::string strings(const std::vector<std::string>& list) {
  std::string out = "[";
  for (std::size_t i = 0; i < list.size(); i++) {
    out += (i == 0 ? "" : ",") + str(list[i]);
  }
  return out + "]";
}

std::string numbers(const std::vector<std::uint32_t>& list) {
  std::string out = "[";
  for (std::size_t i = 0; i < list.size(); i++) {
    out += (i == 0 ? "" : ",") + std::to_string(list[i]);
  }
  return out + "]";
}

std::string countsJson(const MergePreview::Counts& c) {
  return "{\"shapes\":" + std::to_string(c.shapes) + ",\"colors\":" + std::to_string(c.colors) +
         ",\"pictures\":" + std::to_string(c.pictures) + ",\"rodSets\":" +
         std::to_string(c.rodSets) + ",\"problems\":" + std::to_string(c.problems) +
         ",\"solutions\":" + std::to_string(c.solutions) + ",\"takeAparts\":" +
         std::to_string(c.takeAparts) + ",\"games\":" + std::to_string(c.games) +
         ",\"notes\":" + std::to_string(c.notes) + ",\"settings\":" + std::to_string(c.settings) +
         "}";
}

// The prefix of the ids an item's `a` and `b` are written with, as the
// engine's API writes them (s7, c2, r1, p9); empty for a picture's number
// and for an item of no part, which the API leaves out.
std::string_view idPrefix(MergeSection section) {
  switch (section) {
    case MergeSection::Shapes:
      return "s";
    case MergeSection::Colors:
      return "c";
    case MergeSection::RodSets:
      return "r";
    case MergeSection::Problems:
    case MergeSection::Solutions:
    case MergeSection::Games:
    case MergeSection::Settings:
    case MergeSection::PausedSolves:
      return "p";
    case MergeSection::Pictures:
    case MergeSection::Notes:
    case MergeSection::Other:
      break;
  }
  return {};
}

// A list of ids as the API writes them.
std::string ids(std::string_view prefix, const std::vector<app::Id>& list) {
  std::string out = "[";
  for (std::size_t i = 0; i < list.size(); i++) {
    out += (i == 0 ? "\"" : ",\"") + std::string(prefix) + std::to_string(list[i]) + "\"";
  }
  return out + "]";
}

std::string itemJson(const MergeItem& item) {
  std::string out = "{\"key\":" + std::to_string(item.key) + ",\"section\":" +
                    str(app::toString(item.section)) + ",\"status\":" +
                    str(app::toString(item.status));
  const std::string_view prefix = idPrefix(item.section);
  if (item.a && !prefix.empty()) {
    out += ",\"a\":\"" + std::string(prefix) + std::to_string(*item.a) + "\"";
  }
  if (item.b && !prefix.empty()) {
    out += ",\"b\":\"" + std::string(prefix) + std::to_string(*item.b) + "\"";
  }
  if (item.parent) {
    out += ",\"parent\":" + std::to_string(*item.parent);
  }
  out += ",\"subject\":" + str(item.subject) + ",\"detail\":" + str(item.detail) + ",\"choices\":[";
  for (std::size_t i = 0; i < item.choices.size(); i++) {
    out += (i == 0 ? "" : ",") + str(app::toString(item.choices[i]));
  }
  out += "],\"choice\":" + str(app::toString(item.choice)) + ",\"needs\":" + numbers(item.needs);
  if (item.solutions) {
    const app::MergeSolutionCounts& s = *item.solutions;
    out += ",\"solutions\":{\"onlyA\":" + std::to_string(s.onlyA) + ",\"onlyB\":" +
           std::to_string(s.onlyB) + ",\"common\":" + std::to_string(s.common) + ",\"staleB\":" +
           std::to_string(s.staleB) + ",\"fullerB\":" + std::to_string(s.fullerB) + "}";
  }
  return out + ",\"warnings\":" + strings(item.warnings) + "}";
}

}  // namespace

std::string mergeReportText(const MergePlan& plan, const MergePreview& preview,
                            std::string_view nameA, const app::MergeChoices& choices,
                            bool showUnrecognized) {
  std::string out = "Merge \xE2\x80\x9C" + plan.otherName + "\xE2\x80\x9D into \xE2\x80\x9C" +
                    std::string(nameA) + "\xE2\x80\x9D\n";
  std::string_view section;
  for (const MergeItem& item : plan.items) {
    const std::string_view h = heading(item.section);
    if (h != section) {
      out += "\n" + std::string(h) + "\n";
      section = h;
    }
    const std::string indent = item.parent ? "    " : "  ";
    out += indent + padded(app::toString(item.status), 10) + " ";
    if (item.parent) {
      // a problem's solutions, game, settings or paused solve: its subject
      // is the problem's
      out += "[" + std::string(app::toString(item.section)) + "] ";
    }
    out += item.subject;
    if (!item.detail.empty()) {
      out += ": " + item.detail;
    }
    if (!item.choices.empty()) {
      const auto resolved = preview.resolved.find(item.key);
      const MergeChoice choice = resolved == preview.resolved.end() ? item.choice : resolved->second;
      out += " -> " + std::string(app::toString(choice));
      if (std::ranges::find(preview.pulledIn, item.key) != preview.pulledIn.end()) {
        out += " (pulled in)";
      }
      std::string others;
      for (const MergeChoice c : item.choices) {
        if (c != choice) {
          others += (others.empty() ? "" : ", ") + std::string(app::toString(c));
        }
      }
      if (!others.empty()) {
        out += " [or " + others + "]";
      }
    }
    out += '\n';
    for (const std::string& w : item.warnings) {
      out += indent;
      out += "  ! ";
      out += w;
      out += '\n';
    }
  }
  const auto list = [&out](std::string_view title, const std::vector<std::string>& lines) {
    if (!lines.empty()) {
      out += "\n" + std::string(title) + "\n";
      for (const std::string& line : lines) {
        out += "  " + line + "\n";
      }
    }
  };
  list("Renames", preview.renames);
  list("Replaces", preview.replaces);
  // what a file holds that this version can't read or use
  bool headed = false;
  const auto unrecognized = [&](std::string_view name, const app::MergeUnrecognized& u, bool keep) {
    if (u.pieces == 0) {
      return;
    }
    if (!headed) {
      out += "\nUnrecognized data\n";
      headed = true;
    }
    out += "  " + std::string(name) + " holds " + std::to_string(u.pieces) +
           (u.pieces == 1 ? " piece" : " pieces") + " of unrecognized data: " +
           (keep ? "kept" : "left out") + "\n";
    if (showUnrecognized) {
      std::size_t at = 0;
      while (at < u.text.size()) {
        const std::size_t end = u.text.find('\n', at);
        out += "    " + u.text.substr(at, end - at) + "\n";
        at = end == std::string::npos ? u.text.size() : end + 1;
      }
    }
  };
  unrecognized(nameA, plan.unrecognizedA, choices.keepUnrecognizedA);
  unrecognized(plan.otherName, plan.unrecognizedB, choices.keepUnrecognizedB);
  out += "\n" + preview.summary + "\n";
  return out;
}

std::string mergeReportJson(const MergePlan& plan, const MergePreview* preview,
                            const app::MergeOutcome* outcome) {
  std::string out = "{\"plan\":{\"revision\":" + std::to_string(plan.revisionA) +
                    ",\"otherName\":" + str(plan.otherName);
  if (plan.refusal) {
    out += ",\"refusal\":" + str(*plan.refusal);
  }
  out += ",\"items\":[";
  for (std::size_t i = 0; i < plan.items.size(); i++) {
    out += (i == 0 ? "" : ",") + itemJson(plan.items[i]);
  }
  const auto unrecognized = [](const app::MergeUnrecognized& u) {
    return "{\"pieces\":" + std::to_string(u.pieces) + ",\"text\":" + str(u.text) + "}";
  };
  out += "],\"unrecognized\":{\"a\":" + unrecognized(plan.unrecognizedA) +
         ",\"b\":" + unrecognized(plan.unrecognizedB) + "}}";
  if (preview != nullptr) {
    out += ",\"preview\":{\"summary\":" + str(preview->summary) +
           ",\"pulledIn\":" + numbers(preview->pulledIn) + ",\"renames\":" +
           strings(preview->renames) + ",\"replaces\":" + strings(preview->replaces) +
           ",\"differencesLeft\":" + std::to_string(preview->differencesLeft) + ",\"choices\":[";
    // the items with choices, as merge.preview gives them
    bool first = true;
    for (const MergeItem& item : plan.items) {
      const auto resolved = preview->resolved.find(item.key);
      if (item.choices.empty() || resolved == preview->resolved.end()) {
        continue;
      }
      out += std::string(first ? "" : ",") + "{\"item\":" + std::to_string(item.key) +
             ",\"choice\":" + str(app::toString(resolved->second)) + "}";
      first = false;
    }
    out += "],\"names\":[";
    first = true;
    for (const auto& [key, name] : preview->names) {
      out += std::string(first ? "" : ",") + "{\"item\":" + std::to_string(key) +
             ",\"name\":" + str(name) + "}";
      first = false;
    }
    out += "],\"added\":" + countsJson(preview->added) +
           ",\"replaced\":" + countsJson(preview->replaced) + "}";
  }
  if (outcome != nullptr) {
    // merge.apply's fields, but the revision (the engine's own)
    std::string solutions = "[";
    for (const auto& [problem, list] : outcome->solutions) {
      solutions += std::string(solutions.size() == 1 ? "" : ",") + "{\"problem\":\"p" +
                   std::to_string(problem) + "\",\"solutions\":" + ids("sol", list) + "}";
    }
    solutions += ']';
    out += ",\"outcome\":{\"changed\":" + std::string(outcome->changed ? "true" : "false") +
           ",\"summary\":" + str(outcome->summary) + ",\"added\":" + countsJson(outcome->added) +
           ",\"replaced\":" + countsJson(outcome->replaced) +
           ",\"shapes\":" + ids("s", outcome->shapes) +
           ",\"problems\":" + ids("p", outcome->problems) + ",\"solutions\":" + solutions +
           ",\"games\":" + ids("p", outcome->games) +
           ",\"notMerged\":" + std::to_string(outcome->notMerged) +
           ",\"notes\":" + strings(outcome->notes) + "}";
  }
  return out + "}\n";
}

}  // namespace sl::cli
