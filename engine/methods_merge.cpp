// SPDX-License-Identifier: GPL-3.0-or-later
// merge.* (api/merge.json): another puzzle file merged into the open one
// (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md). The other file is read
// into a document no window shows (State::merge), which is never saved.
#include "convert.h"
#include "engine.h"

#include "shapelogic/app/merge.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sl::engine {

namespace {

using app::MergeChoice;
using app::MergeItem;
using app::MergeSection;

// The kind of document id an item's `a` and `b` are (none: a picture's
// number, or no part at all, which the API leaves out).
std::optional<IdKind> itemIdKind(MergeSection section) {
  switch (section) {
    case MergeSection::Shapes:
      return IdKind::Shape;
    case MergeSection::Colors:
      return IdKind::Color;
    case MergeSection::RodSets:
      return IdKind::RodSet;
    case MergeSection::Problems:
    case MergeSection::Solutions:
    case MergeSection::Games:
    case MergeSection::Settings:
    case MergeSection::PausedSolves:
      return IdKind::Problem;
    case MergeSection::Pictures:
    case MergeSection::Notes:
    case MergeSection::Other:
      break;
  }
  return std::nullopt;
}

Json itemJson(const MergeItem& item) {
  Json choices = Json::array();
  for (const MergeChoice c : item.choices) {
    choices.push_back(nameOf(mergeChoiceNames(), c));
  }
  Json j{{"key", item.key},
         {"section", nameOf(mergeSectionNames(), item.section)},
         {"status", nameOf(mergeStatusNames(), item.status)},
         {"subject", item.subject},
         {"detail", item.detail},
         {"choices", std::move(choices)},
         {"choice", nameOf(mergeChoiceNames(), item.choice)},
         {"needs", item.needs},
         {"warnings", item.warnings}};
  if (const std::optional<IdKind> kind = itemIdKind(item.section)) {
    if (item.a) {
      j["a"] = formatId(*kind, *item.a);
    }
    if (item.b) {
      j["b"] = formatId(*kind, *item.b);
    }
  }
  if (item.parent) {
    j["parent"] = *item.parent;
  }
  if (item.solutions) {
    const app::MergeSolutionCounts& c = *item.solutions;
    j["solutions"] = Json{{"onlyA", c.onlyA},
                          {"onlyB", c.onlyB},
                          {"common", c.common},
                          {"staleB", c.staleB},
                          {"fullerB", c.fullerB}};
  }
  return j;
}

Json planJson(const app::MergePlan& plan, std::uint64_t revision) {
  Json items = Json::array();
  for (const MergeItem& item : plan.items) {
    items.push_back(itemJson(item));
  }
  const auto unrecognized = [](const app::MergeUnrecognized& u) {
    return Json{{"pieces", u.pieces}, {"text", u.text}};
  };
  Json j{{"revision", revision},
         {"otherName", plan.otherName},
         {"items", std::move(items)},
         {"unrecognized",
          Json{{"a", unrecognized(plan.unrecognizedA)}, {"b", unrecognized(plan.unrecognizedB)}}}};
  if (plan.refusal) {
    j["refusal"] = *plan.refusal;
  }
  return j;
}

Json countsJson(const app::MergePreview::Counts& c) {
  return Json{{"shapes", c.shapes},       {"colors", c.colors},         {"pictures", c.pictures},
              {"rodSets", c.rodSets},     {"problems", c.problems},     {"solutions", c.solutions},
              {"takeAparts", c.takeAparts}, {"games", c.games},         {"notes", c.notes},
              {"settings", c.settings}};
}

Json previewJson(const app::MergePlan& plan, const app::MergePreview& preview) {
  // the resolved choice of each item that has choices: what a page shows
  // and may send back as it is
  Json choices = Json::array();
  for (const MergeItem& item : plan.items) {
    const auto it = preview.resolved.find(item.key);
    if (!item.choices.empty() && it != preview.resolved.end()) {
      choices.push_back(Json{{"item", item.key}, {"choice", nameOf(mergeChoiceNames(), it->second)}});
    }
  }
  Json names = Json::array();
  for (const auto& [key, name] : preview.names) {
    names.push_back(Json{{"item", key}, {"name", name}});
  }
  return Json{{"summary", preview.summary},
              {"choices", std::move(choices)},
              {"pulledIn", preview.pulledIn},
              {"names", std::move(names)},
              {"renames", preview.renames},
              {"replaces", preview.replaces},
              {"differencesLeft", preview.differencesLeft},
              {"added", countsJson(preview.added)},
              {"replaced", countsJson(preview.replaced)}};
}

Json idsJson(IdKind kind, const std::vector<app::Id>& ids) {
  Json list = Json::array();
  for (const app::Id id : ids) {
    list.push_back(formatId(kind, id));
  }
  return list;
}

// merge.preview's and merge.apply's `choices`: each item once, by key; and
// `keepUnrecognized`, which puzzle's unrecognized data the merge keeps.
app::MergeChoices readChoices(Params& p) {
  app::MergeChoices out;
  if (p.has("keepUnrecognized")) {
    const Json& keep = p.value("keepUnrecognized");
    if (!keep.is_object()) {
      p.fail("'keepUnrecognized' must be {a, b}");
      return out;
    }
    Params k(keep);
    out.keepUnrecognizedA = k.optBoolean("a", out.keepUnrecognizedA);
    out.keepUnrecognizedB = k.optBoolean("b", out.keepUnrecognizedB);
    if (RpcResult<void> e = k.finish(); !e) {
      p.fail("keepUnrecognized: " + e.error().message);
      return out;
    }
  }
  const Json& list = p.value("choices");
  if (!list.is_array()) {
    p.fail("'choices' must be a list of {item, choice}");
    return out;
  }
  for (const Json& entry : list) {
    if (!entry.is_object()) {
      p.fail("'choices' must be a list of {item, choice}");
      return out;
    }
    Params c(entry);
    const auto item = static_cast<std::uint32_t>(c.integer("item", 0, 0xFFFFFFFF));
    const MergeChoice choice = c.choice("choice", mergeChoiceNames());
    if (RpcResult<void> e = c.finish(); !e) {
      p.fail("choices: " + e.error().message);
      return out;
    }
    if (!out.byItem.emplace(item, choice).second) {
      p.fail("choices: item " + std::to_string(item) + " is given twice");
      return out;
    }
  }
  return out;
}

// The other file, or why there is none.
RpcResult<State::MergeSide*> side(State& s) {
  if (!s.merge) {
    return coreError(Errc::InvalidState, "open a file to merge first (merge.open)");
  }
  return &*s.merge;
}

// The list, or why there is none.
RpcResult<State::MergeSide*> sideWithPlan(State& s) {
  SLE_TRY(State::MergeSide * m, side(s));
  if (!m->plan) {
    return coreError(Errc::InvalidState, "make the list of what differs first (merge.plan)");
  }
  return m;
}

Reply mergeOpen(State& s, Params& p) {
  const std::optional<std::string> path = p.optString("path");
  const std::optional<std::string> data = p.optString("data");
  const std::optional<std::string> given = p.optString("name");
  SLE_CHECK(p.finish());
  if (path.has_value() == data.has_value()) {
    return coreError(Errc::InvalidArgument, "give the file's 'path' or its 'data', one of the two");
  }
  if (path && given) {
    return coreError(Errc::InvalidArgument, "'name' goes only with 'data': a path names its file");
  }
  if (data && !given) {
    return coreError(Errc::InvalidArgument, "give the file's 'name' with its 'data'");
  }
  std::string name;
  if (path) {
    if (path->empty()) {
      return coreError(Errc::InvalidArgument, "'path' is empty");
    }
    name = std::filesystem::path(*path).filename().string();
    if (name.empty()) {
      return coreError(Errc::InvalidArgument, "'path' names no file");
    }
  } else {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): checked above: data goes with a name
    name = *given;
    if (name.empty()) {
      return coreError(Errc::InvalidArgument, "'name' is empty");
    }
  }
  // the name goes into the list's words, the undo step's label and the list
  // of changes since the save, whether given or a path's (a file's name may
  // hold a newline on macOS and Linux)
  SLE_CHECK(checkFileName(name));
  // B is only read: the document's settings keep no undo for it
  const app::DocumentSettings settings{0};
  Result<app::Document> d = [&]() -> Result<app::Document> {
    if (path) {
      return app::Document::open(*path, settings);
    }
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): one of the two is given
    const std::optional<std::string> bytes = base64Decode(*data);
    if (!bytes) {
      return fail(Errc::InvalidArgument, "'data' is not base64");
    }
    return app::Document::openBytes(*bytes, settings);
  }();
  SLE_CHECK(d);
  // an earlier one goes, with its list
  s.merge.reset();
  s.merge.emplace(State::MergeSide{std::move(*d), name, std::nullopt});
  const Puzzle& b = s.merge->doc.puzzle();
  std::uint64_t solutions = 0;
  for (unsigned int i = 0; i < b.getNumberOfProblems(); i++) {
    solutions += b.getProblem(i).getNumberOfSavedSolutions();
  }
  return Json{{"name", name},
              {"grid", nameOf(gridNames(), b.getGridType().getType())},
              {"shapes", b.getNumberOfShapes()},
              {"problems", b.getNumberOfProblems()},
              {"solutions", solutions}};
}

Reply mergePlanReply(State& s, Params& p) {
  SLE_CHECK(p.finish());
  SLE_TRY(State::MergeSide * m, side(s));
  // The games compared are the engine's: the page hands each over as it
  // is played (document.setPlayState, decision 0057). A list refused (a
  // solve running) leaves the one made before.
  SLE_TRY(app::MergePlan plan, app::mergePlan(s.document(), m->doc, m->name));
  m->plan = std::move(plan);
  return planJson(*m->plan, s.revision());
}

Reply mergePreviewReply(State& s, Params& p) {
  const app::MergeChoices choices = readChoices(p);
  SLE_CHECK(p.finish());
  SLE_TRY(const State::MergeSide* m, sideWithPlan(s));
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): sideWithPlan checked it
  const app::MergePlan& plan = *m->plan;
  SLE_TRY(const app::MergePreview preview, app::mergePreview(plan, choices));
  return previewJson(plan, preview);
}

Reply mergeApply(State& s, Params& p) {
  const app::MergeChoices choices = readChoices(p);
  SLE_CHECK(p.finish());
  SLE_TRY(const State::MergeSide* m, sideWithPlan(s));
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): sideWithPlan checked it
  const app::MergePlan& plan = *m->plan;
  // The choices as merge.preview resolves them: what a chosen item needs
  // comes with it, so what is merged is what the preview showed. The
  // merge itself refuses a choice the needs overrule, and one for an item
  // without choices: it is given each item with choices, resolved.
  SLE_TRY(const app::MergePreview preview, app::mergePreview(plan, choices));
  app::MergeChoices resolved;
  resolved.keepUnrecognizedA = choices.keepUnrecognizedA;
  resolved.keepUnrecognizedB = choices.keepUnrecognizedB;
  for (const MergeItem& item : plan.items) {
    if (!item.choices.empty()) {
      resolved.byItem[item.key] = preview.resolved.at(item.key);
    }
  }
  SLE_TRY(const app::MergeOutcome done, s.document().applyMerge(m->doc, plan, resolved));
  Json solutions = Json::array();
  for (const auto& [problem, ids] : done.solutions) {
    solutions.push_back(Json{{"problem", formatId(IdKind::Problem, problem)},
                             {"solutions", idsJson(IdKind::Solution, ids)}});
  }
  return Json{{"revision", s.revision()},
              {"changed", done.changed},
              {"summary", done.summary},
              {"added", countsJson(done.added)},
              {"replaced", countsJson(done.replaced)},
              {"shapes", idsJson(IdKind::Shape, done.shapes)},
              {"problems", idsJson(IdKind::Problem, done.problems)},
              {"solutions", std::move(solutions)},
              {"games", idsJson(IdKind::Problem, done.games)},
              {"notMerged", done.notMerged},
              {"notes", done.notes}};
}

Reply mergeClose(State& s, Params& p) {
  SLE_CHECK(p.finish());
  s.merge.reset();
  return Json::object();
}

Reply mergeShapeMesh(State& s, Params& p) {
  const app::Id shape = p.id("shape", IdKind::Shape);
  const mesh::MeshStyle style =
      p.optChoice("style", meshStyleNames()).value_or(mesh::MeshStyle::Drawing);
  const std::optional<std::int64_t> transformation = p.maybeInteger("transformation", 0, 0xFFFF);
  SLE_CHECK(p.finish());
  SLE_TRY(const State::MergeSide* m, side(s));
  std::optional<unsigned int> turned;
  if (transformation) {
    turned = static_cast<unsigned int>(*transformation);
  }
  SLE_TRY(const mesh::DrawMesh mesh, m->doc.shapeMesh(shape, style, turned));
  return meshReply(s, mesh);
}

}  // namespace

void addMergeMethods(MethodTable& t) {
  t["merge.open"] = mergeOpen;
  t["merge.plan"] = mergePlanReply;
  t["merge.preview"] = mergePreviewReply;
  t["merge.apply"] = mergeApply;
  t["merge.close"] = mergeClose;
  t["merge.shapeMesh"] = mergeShapeMesh;
}

}  // namespace sl::engine
