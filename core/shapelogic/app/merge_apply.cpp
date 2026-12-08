// SPDX-License-Identifier: GPL-3.0-or-later
// Document::applyMerge (merge.h): a puzzle merged into the open one as one
// undo step. The choices are resolved as the dry run resolves them
// (mergePreview), then B's parts come in in this order, each needing those
// before it: colors, shapes (with their pictures), rod sets, problems (with
// their settings, solutions, results and games), the notes. Every number of
// B that names a part goes through a map from B's places to A's, which
// grows as parts are added. Before the step is kept, what was taken is
// keyed again in A and compared with B's (verify); a merge that fails there
// is put back by its StepGuard.
//
// Left to the plan's stage 4 (refused here, laterStage): on the sliding
// grid a shape or a problem added, a shape's cells, a board or a problem's
// definition replaced (the boards above the pieces, their numbers, the
// stamps, the parts synced); and a rod set replaced (the stacks of the
// problems on it).
#include "shapelogic/app/document.h"
#include "shapelogic/app/document_internal.h"
#include "shapelogic/app/list_words.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/grid/shape_image.h"
#include "shapelogic/grid/tray_border.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/puzzle_image.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/model/stacking_types.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sl::app {

namespace {

using words::counted;
using words::inQuotes;
using words::number;

// A plan that is not the list of the two documents it is applied to.
std::unexpected<Error> notOfThese() {
  return fail(Errc::InvalidArgument,
              "the list was not made for these two puzzles: make it again");
}

// What verify() found: the merge is put back.
std::unexpected<Error> notApplied(const std::string& why) {
  return fail(Errc::Internal, "the merge was not applied, and nothing changed: " + why);
}

// Whose results a merged problem keeps when both have some: a finished
// solve's over a paused one's over those of a problem edited since.
int resultsRank(const Problem& problem) {
  switch (problem.getSolveState()) {
    case ProblemState::Solved:
      return 3;
    case ProblemState::Solving:
      return 2;
    case ProblemState::Unknown:
      return 1;
    case ProblemState::Unsolved:
      break;
  }
  return 0;
}

// How much of a take-apart a solution holds: all of it, its summary, none.
int takeApartRank(const Solution& solution) {
  return solution.getDisassembly() != nullptr      ? 2
         : solution.getSeparationInfo() != nullptr ? 1
                                                   : 0;
}

// The shapes a problem names: its pieces, result and goal, and those its
// stacks and its slide marks name.
std::set<unsigned int> shapesNamed(const Problem& problem) {
  std::set<unsigned int> out;
  for (const Part& part : problem.getParts()) {
    out.insert(part.shapeId);
  }
  if (problem.resultValid()) {
    out.insert(problem.getResultId());
  }
  if (problem.goalValid()) {
    out.insert(problem.getGoalId());
  }
  for (const stacking::StackMap* map : {&problem.startStacks(), &problem.goalStacks()}) {
    for (const std::vector<stacking::DiskRef>& rod : map->rods) {
      for (const stacking::DiskRef& disc : rod) {
        out.insert(disc.shapeId);
      }
    }
  }
  const SlideMarks& marks = problem.slideMarks();
  for (std::size_t i = 0; i < marks.size(); i++) {
    for (const bool goal : {false, true}) {
      if (const unsigned int mark = marks.get(i, goal); mark != 0) {
        out.insert(mark - 1);
      }
    }
  }
  return out;
}

// Whether a map from B's places to A's is one: as long as B's list, every
// entry a place of A or none, no place of A given twice.
bool mapHolds(const PlaceMap& map, std::size_t ofB, std::size_t ofA) {
  if (map.size() != ofB) {
    return false;
  }
  std::set<unsigned int> seen;
  return std::ranges::all_of(map, [&](unsigned int place) {
    return place == kNoPlace || (place < ofA && seen.insert(place).second);
  });
}

}  // namespace

class Document::MergeApplier {
 public:
  MergeApplier(Document& a, const Document& b, const MergePlan& plan, const MergePreview& preview)
      : d_(a),
        pa_(*a.puzzle_),
        b_(b),
        pb_(b.puzzle()),
        plan_(plan),
        preview_(preview),
        shapes_(plan.maps.shapes),
        colors_(plan.maps.colors),
        rodSets_(plan.maps.rodSets),
        problemsA_(pa_.getNumberOfProblems()) {
    for (const auto& [idB, idA] : plan.maps.pictures) {
      pictures_[static_cast<int>(idB)] = static_cast<int>(idA);
    }
    for (const Document::PlayState& g : b.playStates()) {
      gamesB_[g.problem] = g.game;
    }
  }

  // What can be told before anything changes: the plan is of these two
  // documents, and the merge is one this version makes.
  [[nodiscard]] Result<void> check() {
    const std::vector<MergeItem>& items = plan_.items;
    if (plan_.data.size() != items.size() || preview_.resolved.size() != items.size() ||
        !mapHolds(plan_.maps.shapes, pb_.getNumberOfShapes(), pa_.getNumberOfShapes()) ||
        !mapHolds(plan_.maps.colors, pb_.colorNumber(), pa_.colorNumber()) ||
        !mapHolds(plan_.maps.rodSets, pb_.rodSetCount(), pa_.rodSetCount())) {
      return notOfThese();
    }
    unsigned int colors = pa_.colorNumber();
    for (const MergeItem& item : items) {
      const MergeItemData& data = plan_.data[item.key];
      if (item.key != static_cast<std::uint32_t>(&item - items.data()) ||
          !preview_.resolved.contains(item.key) || (item.parent && *item.parent >= item.key)) {
        return notOfThese();
      }
      // the places the item names, and the maps that say the same
      std::size_t countA = 0;
      std::size_t countB = 0;
      const PlaceMap* map = nullptr;
      switch (item.section) {
        case MergeSection::Shapes:
          countA = pa_.getNumberOfShapes();
          countB = pb_.getNumberOfShapes();
          map = &plan_.maps.shapes;
          break;
        case MergeSection::Colors:
          countA = pa_.colorNumber();
          countB = pb_.colorNumber();
          map = &plan_.maps.colors;
          break;
        case MergeSection::RodSets:
          countA = pa_.rodSetCount();
          countB = pb_.rodSetCount();
          map = &plan_.maps.rodSets;
          break;
        case MergeSection::Problems:
        case MergeSection::Solutions:
        case MergeSection::Games:
        case MergeSection::Settings:
        case MergeSection::PausedSolves:
          countA = pa_.getNumberOfProblems();
          countB = pb_.getNumberOfProblems();
          break;
        case MergeSection::Pictures:
        case MergeSection::Notes:
        case MergeSection::Other:
          continue;
      }
      const bool inA = item.status != MergeStatus::OnlyB;
      const bool inB = item.status != MergeStatus::OnlyA;
      // (a problem's solutions, game, settings and paused solve are of a
      // matched problem, whatever their own status says)
      const bool child = map == nullptr && item.section != MergeSection::Problems;
      if (child != item.parent.has_value() ||
          ((inA || child) && data.placeA >= countA) || ((inB || child) && data.placeB >= countB)) {
        return notOfThese();
      }
      if (map != nullptr && inB && (*map)[data.placeB] != (inA ? data.placeA : kNoPlace)) {
        return notOfThese();
      }
      if (item.section == MergeSection::Colors) {
        colors += adds(item) ? 1 : 0;
        if (item.status == MergeStatus::Different) {
          recolored_.insert(data.placeB);
        }
      }
      if (child) {
        const MergeItem& parent = items[*item.parent];
        if (parent.section != MergeSection::Problems ||
            plan_.data[parent.key].placeA != data.placeA ||
            plan_.data[parent.key].placeB != data.placeB) {
          return notOfThese();
        }
        Kids& kids = kids_[parent.key];
        (item.section == MergeSection::Settings    ? kids.settings
         : item.section == MergeSection::Solutions ? kids.solutions
         : item.section == MergeSection::Games     ? kids.game
                                                   : kids.paused) = item.key;
      }
    }
    if (colors > Puzzle::kMaxColors) {
      return fail(Errc::InvalidArgument,
                  "a puzzle has at most " + std::to_string(Puzzle::kMaxColors) + " colors");
    }
    return laterStage();
  }

  // The merge itself, inside the command's step. An error leaves the step
  // to its guard, which puts back what was changed.
  [[nodiscard]] Result<void> apply() {
    // A's colors that B has none for: a problem taken from B allows each on
    // itself, as a problem of A was given the rule when the color was added
    {
      std::set<unsigned int> matched(colors_.begin(), colors_.end());
      for (unsigned int c = 0; c < pa_.colorNumber(); c++) {
        if (!matched.contains(c)) {
          colorsOnlyA_.push_back(c);
        }
      }
    }
    // what no targeted snapshot holds: a color or a rod set added
    const bool whole = std::ranges::any_of(plan_.items, [this](const MergeItem& item) {
      return (item.section == MergeSection::Colors || item.section == MergeSection::RodSets) &&
             adds(item);
    });
    if (whole) {
      d_.touchWhole();
      d_.endSessions();
    }
    for (const MergeItem& item : plan_.items) {
      Result<void> done;
      switch (item.section) {
        case MergeSection::Colors:
          colorItem(item);
          break;
        case MergeSection::Shapes:
          done = shapeItem(item);
          break;
        case MergeSection::RodSets:
          rodSetItem(item);
          break;
        case MergeSection::Problems:
          done = problemItem(item);
          break;
        case MergeSection::Notes:
          notesItem(item);
          break;
        // a picture comes with the shape that shows it; a problem's
        // solutions, game, settings and paused solve with the problem's
        // item; what this version does not read is not merged
        case MergeSection::Pictures:
        case MergeSection::Solutions:
        case MergeSection::Games:
        case MergeSection::Settings:
        case MergeSection::PausedSolves:
        case MergeSection::Other:
          break;
      }
      if (!done) {
        return done;
      }
    }
    return {};
  }

  // Every part taken from B keyed again in A and compared with B's: the
  // shapes' cells, the problems' definitions over the parts they name, each
  // solution's key, and each united list against the two it was made of.
  [[nodiscard]] Result<void> verify() {
    if (d_.ids_.shapes.size() != pa_.getNumberOfShapes() ||
        d_.ids_.colors.size() != pa_.colorNumber() ||
        d_.ids_.problems.size() != pa_.getNumberOfProblems() ||
        d_.ids_.rodSets.size() != pa_.rodSetCount()) {
      return notApplied("the ids do not follow the lists");
    }
    for (const auto& [a, b] : takenShapes_) {
      if (Result<void> r = sameShape(a, b); !r) {
        return r;
      }
    }
    for (const Taken& t : takenProblems_) {
      if (Result<void> r = sameProblem(t); !r) {
        return r;
      }
    }
    for (const auto& [places, checks] : solutionChecks_) {
      const Problem& problem = pa_.getProblem(places.first);
      SolutionKeyer keyer(pa_, problem, SolutionSymmetry{});
      std::map<std::uint64_t, unsigned int> at;
      for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
        at[problem.getSavedSolution(s).getId()] = s;
      }
      for (const auto& [id, key] : checks) {
        const auto it = at.find(id);
        if (it == at.end() || keyer.key(problem.getSavedSolution(it->second)) != key) {
          return notApplied("a solution of " + problemWords(places.first) +
                            " does not fill the cells it filled in " + plan_.otherName);
        }
      }
    }
    for (const United& u : united_) {
      std::vector<MergeKey> keys = solutionKeys(pa_, pa_.getProblem(u.problem), u.symmetry);
      std::sort(keys.begin(), keys.end());
      if (!std::ranges::includes(keys, u.expected)) {
        return notApplied(problemWords(u.problem) + " lost a solution");
      }
    }
    return {};
  }

  // What the command tells of its change (lastChange_'s lists); no shape
  // and no problem moved or went, so the lists name all that changed.
  void report() {
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      if (changedShapes_.contains(i)) {
        d_.lastChange_.shapes.push_back(d_.ids_.shapes[i]);
      }
    }
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      if (allProblems_ || changedProblems_.contains(p)) {
        d_.lastChange_.problems.push_back(d_.ids_.problems[p]);
      }
    }
  }

  [[nodiscard]] std::uint32_t what() const { return what_; }
  [[nodiscard]] MergeOutcome& outcome() { return outcome_; }

 private:
  // The items that belong to a problem's item.
  struct Kids {
    std::optional<std::uint32_t> settings;
    std::optional<std::uint32_t> solutions;
    std::optional<std::uint32_t> game;
    std::optional<std::uint32_t> paused;
  };
  // A problem of A whose definition is B's `b`: taken from B (`whole`), or
  // A's own that the plan found the same and that took solutions of B's.
  struct Taken {
    unsigned int a = 0;
    unsigned int b = 0;
    bool whole = false;
  };
  // A list of solutions united: the keys it must hold, sorted.
  struct United {
    unsigned int problem = 0;
    SolutionSymmetry symmetry;
    std::vector<MergeKey> expected;
  };

  [[nodiscard]] MergeChoice choice(const MergeItem& item) const {
    return preview_.resolved.at(item.key);
  }
  [[nodiscard]] MergeChoice choice(std::uint32_t key) const { return preview_.resolved.at(key); }

  // Whether the item's part of B is added to A's list.
  [[nodiscard]] bool adds(const MergeItem& item) const {
    const MergeChoice c = choice(item);
    return (item.status == MergeStatus::OnlyB && c == MergeChoice::Add) ||
           c == MergeChoice::KeepBoth;
  }

  // What the plan's stage 4 builds: refused until then, before anything
  // changes.
  [[nodiscard]] Result<void> laterStage() const {
    const bool slides = sliding::isSliding(pa_);
    for (const MergeItem& item : plan_.items) {
      const MergeChoice c = choice(item);
      const MergeItemData& data = plan_.data[item.key];
      const bool takes = adds(item) || c == MergeChoice::TakeB;
      // On the sliding grid a shape added, a shape's cells replaced and a
      // board replaced change the boards' order and numbers, the stamps and
      // the problems' parts. A piece's name, look and picture taken in
      // place change none of them.
      const bool board = item.section == MergeSection::Shapes && c == MergeChoice::TakeB &&
                         (sliding::isStartGoalShape(&pa_.getShape(data.placeA)) ||
                          sliding::isStartGoalShape(&pb_.getShape(data.placeB)));
      if (slides && takes &&
          ((item.section == MergeSection::Shapes &&
            (adds(item) || data.contentDiffers || board)) ||
           (item.section == MergeSection::Problems && (adds(item) || data.contentDiffers)))) {
        return fail(Errc::Unsupported,
                    item.subject + ": the shapes and problems of a sliding puzzle are not added "
                                   "or replaced by a merge yet, only its solutions, games, "
                                   "settings, colors, notes and its pieces\xE2\x80\x99 names and "
                                   "pictures");
      }
      if (item.section == MergeSection::RodSets && c == MergeChoice::TakeB) {
        return fail(Errc::Unsupported, item.subject + ": a rod set is not replaced by a merge yet");
      }
    }
    return {};
  }

  [[nodiscard]] std::string problemWords(unsigned int p) const {
    return words::subjectOf("Problem", pa_.getProblem(p).getName(), Document::problemLabel(p));
  }

  // ---- colors ----

  void colorItem(const MergeItem& item) {
    const MergeItemData& data = plan_.data[item.key];
    if (adds(item)) {
      const Rgb rgb = pb_.getColor(data.placeB);
      (void)pa_.addColor(rgb.r, rgb.g, rgb.b);
      // pieces of the new color may go on cells of it (Document::addColor)
      const unsigned int number = pa_.colorNumber();
      for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
        pa_.getProblem(p).allowPlacement(pa_, number, number);
      }
      d_.ids_.colors.push_back(d_.newId());
      colors_[data.placeB] = number - 1;
      allProblems_ = true;
      what_ |= kChangeColors | kChangeProblems;
      outcome_.added.colors++;
    } else if (choice(item) == MergeChoice::TakeB) {
      const Rgb rgb = pb_.getColor(data.placeB);
      d_.touchColor(data.placeA);
      pa_.changeColor(data.placeA, rgb.r, rgb.g, rgb.b);
      what_ |= kChangeColors;
      outcome_.replaced.colors++;
    }
  }

  // ---- shapes ----

  // B's picture in A: the one A holds with the same bytes, or B's added.
  [[nodiscard]] int picture(int idB) {
    if (idB < 0) {
      return idB;
    }
    auto it = pictures_.find(idB);
    if (it == pictures_.end()) {
      const PuzzleImage* image = pb_.findImage(idB);
      if (image == nullptr) {
        return -1;
      }
      const unsigned int idA =
          pa_.addImage(ImageInfo{image->type, image->width, image->height}, *image->bytes);
      it = pictures_.emplace(idB, static_cast<int>(idA)).first;
    }
    // (a picture no shape of A shows is not in A's file: it comes with this one)
    if (!pa_.imageUsed(static_cast<unsigned int>(it->second)) &&
        picturesBrought_.insert(it->second).second) {
      outcome_.added.pictures++;
    }
    return it->second;
  }

  // B's shape `j` as a shape of A: its cells' colors and its pictures by
  // A's numbers.
  [[nodiscard]] Result<std::unique_ptr<Voxel>> shapeOfB(unsigned int j) {
    std::unique_ptr<Voxel> v = pb_.getShape(j).clone();
    if (!v->remapColors(colors_)) {
      return notApplied("a shape of " + plan_.otherName + " has a color that was not taken");
    }
    ShapeImages images = v->getImages();
    for (ShapeImage& image : images) {
      image.id = picture(image.id);
    }
    v->setImages(std::move(images));
    TrayBorder border = v->getBorder();
    for (ShapeImage& image : border.images) {
      image.id = picture(image.id);
    }
    v->setBorder(border);
    return v;
  }

  [[nodiscard]] bool shapeUidUsed(std::uint64_t uid) const {
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      if (pa_.getShape(i).getUid() == uid) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] Result<void> shapeItem(const MergeItem& item) {
    const MergeItemData& data = plan_.data[item.key];
    const MergeChoice c = choice(item);
    if (adds(item)) {
      Result<std::unique_ptr<Voxel>> v = shapeOfB(data.placeB);
      if (!v) {
        return std::unexpected(v.error());
      }
      // The shape B has under this uid, unless A keeps its own beside it
      // (a copy is a shape of its own) or has the uid already.
      if (c == MergeChoice::KeepBoth || shapeUidUsed((*v)->getUid())) {
        (*v)->renewUid();
        (*v)->setHistory({});
      }
      if (const auto name = preview_.names.find(item.key); name != preview_.names.end()) {
        (*v)->setName(name->second);
      }
      d_.touchAppendedShape();
      const unsigned int place = pa_.addShape(std::move(*v));
      d_.ids_.shapes.push_back(d_.newId());
      shapes_[data.placeB] = place;
      takenShapes_.emplace_back(place, data.placeB);
      changedShapes_.insert(place);
      what_ |= kChangeShapes;
      outcome_.added.shapes++;
      outcome_.shapes.push_back(d_.ids_.shapes.back());
      return {};
    }
    if (c != MergeChoice::TakeB) {
      return {};
    }
    Result<std::unique_ptr<Voxel>> v = shapeOfB(data.placeB);
    if (!v) {
      return std::unexpected(v.error());
    }
    // in place: the shape stays A's (its uid, its saved states)
    const Voxel& was = pa_.getShape(data.placeA);
    (*v)->setUid(was.getUid());
    (*v)->setHistory(was.getHistory());
    // (a disc of another size is another piece to a stacking problem)
    const bool differs = data.contentDiffers || was.getDiskSize() != (*v)->getDiskSize();
    if (!data.contentDiffers) {
      // the same cells: A's solutions stay where its hotspot puts them
      (*v)->setHotspot(was.getHx(), was.getHy(), was.getHz());
    }
    d_.touchShape(data.placeA);
    (void)pa_.replaceShape(data.placeA, std::move(*v));
    takenShapes_.emplace_back(data.placeA, data.placeB);
    changedShapes_.insert(data.placeA);
    what_ |= kChangeShapes;
    outcome_.replaced.shapes++;
    if (differs) {
      // A's problems that use it were solved for the shape as it was: their
      // solutions stay, their counts go (the preview said so)
      for (unsigned int p = 0; p < problemsA_; p++) {
        Problem& problem = pa_.getProblem(p);
        if (!shapesNamed(problem).contains(data.placeA)) {
          continue;
        }
        d_.endSession(p);
        if (problem.getSolveState() != ProblemState::Unsolved ||
            problem.getNumberOfSavedSolutions() > 0 || !problem.getPending().empty() ||
            !problem.otherTilts().empty()) {
          d_.touchProblem(p);
          problem.definitionChanged();
          changedProblems_.insert(p);
          what_ |= kChangeSolutions;
        }
      }
    }
    return {};
  }

  // ---- rod sets ----

  void rodSetItem(const MergeItem& item) {
    if (!adds(item)) {
      return;  // (one replaced: the plan's stage 4, refused in laterStage)
    }
    const MergeItemData& data = plan_.data[item.key];
    stacking::RodSet rodSet = pb_.getRodSet(data.placeB);
    if (const auto name = preview_.names.find(item.key); name != preview_.names.end()) {
      rodSet.name = name->second;
    }
    rodSets_[data.placeB] = pa_.addRodSet(rodSet);
    d_.ids_.rodSets.push_back(d_.newId());
    what_ |= kChangeRodSets;
    outcome_.added.rodSets++;
  }

  // ---- solutions ----

  // Whether a problem of A holds placements of shape `a`: saved solutions,
  // assemblies to take apart, the other tilts' assemblies.
  [[nodiscard]] bool placedInA(unsigned int a) const {
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      const Problem& problem = pa_.getProblem(p);
      if ((problem.getNumberOfSavedSolutions() > 0 || !problem.getPending().empty() ||
           !problem.otherTilts().empty()) &&
          problem.usesShape(a)) {
        return true;
      }
    }
    return false;
  }

  // Before solutions of B come onto the pieces of `target`: a piece of A
  // whose hotspot is not where a solve puts it, and that nothing of A is
  // placed by, gets it there now, as the next solve would do anyway
  // (prepareShapesForSolving moves every shape's and leaves the saved
  // solutions as they are: solutions merged onto the hotspot as it was
  // would then lie one move of it off). A stacking disc is placed by its
  // center, wherever its hotspot is.
  void alignHotspots(const Problem& target) {
    if (stacking::isStacking(pa_)) {
      return;
    }
    for (const Part& part : target.getParts()) {
      Voxel& v = pa_.getShape(part.shapeId);
      if (v.hasInitialHotspot() || placedInA(part.shapeId)) {
        continue;
      }
      d_.touchShape(part.shapeId);
      v.initHotspot();
      changedShapes_.insert(part.shapeId);
      what_ |= kChangeShapes;
    }
  }

  // B's solution for A's shapes; none when it cannot be told to fill the
  // same cells there.
  [[nodiscard]] static std::optional<Solution> moved(SolutionRebaser& rebaser,
                                                     const Solution& solution) {
    return rebaser.needed() ? rebaser.rebased(solution) : std::optional<Solution>(solution);
  }

  // What a solve left in B's problem, made `target`'s (takeResultsFrom was
  // called): its placements moved to A's hotspots, or dropped where they
  // cannot be.
  void moveResults(Problem& target, SolutionRebaser& rebaser, const std::string& subject) {
    if (!rebaser.needed()) {
      return;
    }
    std::uint64_t dropped = 0;
    for (PendingAssembly& pending : target.takePending()) {
      std::optional<Solution> at = rebaser.rebased(Solution(pending.assembly, 0));
      if (at) {
        pending.assembly = std::move(at->getAssembly());
        target.addPending(std::move(pending));
      } else {
        dropped++;
      }
    }
    if (dropped != 0) {
      outcome_.notes.push_back(subject + ": " +
                               counted(dropped, "assembly", "assemblies") +
                               " still to take apart could not be moved to this puzzle\xE2\x80\x99s "
                               "shapes and " +
                               (dropped == 1 ? "was" : "were") + " left out");
    }
    if (!target.otherTilts().empty()) {
      // (their assemblies are placements on boards of their own)
      target.clearOtherTilts();
      outcome_.notes.push_back(subject + ": what the other tilts of the tray found was left out");
    }
  }

  // The counts never below the saved list a merge made.
  void raiseCounts(Problem& problem, const std::string& subject) {
    if (problem.getSolveState() != ProblemState::Solving &&
        problem.getSolveState() != ProblemState::Solved) {
      return;
    }
    std::uint64_t apart = 0;
    for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
      apart += problem.getSavedSolution(s).getDisassemblyInfo() != nullptr ? 1 : 0;
    }
    // (a sliding or stacking solve counts one assembly a start, whatever
    // the paths it saved)
    const bool paths = sliding::isSliding(pa_) || stacking::isStacking(pa_);
    const std::uint64_t was = problem.getNumSolutions();
    if (problem.raiseCounts(paths ? 0 : problem.getNumberOfSavedSolutions(), apart) &&
        was < apart) {
      outcome_.notes.push_back(subject + ": the solve counted " + counted(was, "solution") +
                               "; the merge keeps " + number(apart));
    }
  }

  // The solutions and results of B's problem `q` merged into A's `p`, which
  // the plan found the same problem: `item` is their solutions item.
  [[nodiscard]] Result<void> mergeSolutions(unsigned int p, unsigned int q, const MergeItem& item,
                                            const Kids& kids) {
    if (plan_.data[item.key].contentDiffers) {
      return {};  // each side's stay with the problem they were found for
    }
    Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    const MergeChoice c = choice(item);
    // B's solutions that A lacks come in, and:
    bool fromB = false;  // B's results in place of A's
    bool only = false;   // A's solutions that B lacks go
    if (A.getSolveState() == ProblemState::Solving && B.getSolveState() == ProblemState::Solving) {
      // two positions cannot be merged: the one kept keeps its solutions
      // alone (a solve carried on would find the other's again as new)
      if (!kids.paused || choice(*kids.paused) != MergeChoice::TakeB) {
        return {};
      }
      fromB = only = true;
    } else if (c == MergeChoice::TakeB || (item.status == MergeStatus::OnlyB && adds(item))) {
      fromB = only = true;
    } else if (c == MergeChoice::Union) {
      fromB = resultsRank(B) > resultsRank(A);
    } else {
      return {};
    }
    const auto planned = std::ranges::find_if(
        plan_.solutionKeys, [&](const MergeSolutionKeys& k) { return k.item == item.key; });
    if (planned == plan_.solutionKeys.end()) {
      return notOfThese();
    }
    const SolutionSymmetry symmetry = planned->symmetry;

    // what there is to do
    const std::vector<MergeKey> keysA = solutionKeys(pa_, A, symmetry);
    std::map<MergeKey, unsigned int> atA;
    for (unsigned int s = 0; s < keysA.size(); s++) {
      atA.emplace(keysA[s], s);
    }
    SolutionKeyer keyerB(pb_, B, symmetry);
    std::vector<MergeKey> keysB;
    std::set<MergeKey> inB;
    std::vector<unsigned int> fresh;                             // of B, to add
    std::vector<std::pair<unsigned int, unsigned int>> fuller;  // (of B, of A): B's holds more
    std::set<unsigned int> fullerTaken;
    for (unsigned int s = 0; s < B.getNumberOfSavedSolutions(); s++) {
      const MergeKey key = keyerB.key(B.getSavedSolution(s));
      keysB.push_back(key);
      const bool first = inB.insert(key).second;
      if (const auto it = atA.find(key); it != atA.end()) {
        // the same solution: the one with more of its take-apart is kept
        if (takeApartRank(B.getSavedSolution(s)) > takeApartRank(A.getSavedSolution(it->second)) &&
            fullerTaken.insert(it->second).second) {
          fuller.emplace_back(s, it->second);
        }
      } else if (first) {
        fresh.push_back(s);
      }
    }
    std::set<std::uint64_t> gone;  // ids of A's that B lacks
    if (only) {
      for (unsigned int s = 0; s < keysA.size(); s++) {
        if (!inB.contains(keysA[s])) {
          gone.insert(A.getSavedSolution(s).getId());
        }
      }
    }
    const bool results = fromB && !A.sameResultsAs(B);
    if (fresh.empty() && fuller.empty() && gone.empty() && !results) {
      return {};
    }

    takenProblems_.push_back(Taken{p, q, false});
    if (!fresh.empty() || !fuller.empty() || (results && !B.getPending().empty())) {
      alignHotspots(A);
    }
    d_.touchProblem(p);
    d_.endSession(p);
    SolutionRebaser rebaser(pb_, B, pa_, A);
    SolutionKeyer rawB(pb_, B, SolutionSymmetry{});
    std::vector<std::pair<std::uint64_t, MergeKey>>& checks = solutionChecks_[{p, q}];
    std::vector<Id>& brought = outcome_.solutions[d_.ids_.problems[p]];
    std::set<MergeKey> left;  // keys of B's that could not be moved
    for (const auto& [ofB, ofA] : fuller) {
      const Solution& solution = B.getSavedSolution(ofB);
      if (std::optional<Solution> at = moved(rebaser, solution)) {
        A.removeSolution(ofA);
        const std::uint64_t id = A.adoptSolution(std::move(*at), ofA);
        checks.emplace_back(id, rawB.key(solution));
        brought.push_back(id);
      }
      // (else A's stays: the same solution, with less of its take-apart)
    }
    std::uint64_t added = 0;
    for (const unsigned int ofB : fresh) {
      const Solution& solution = B.getSavedSolution(ofB);
      if (std::optional<Solution> at = moved(rebaser, solution)) {
        const std::uint64_t id = A.adoptSolution(std::move(*at));
        checks.emplace_back(id, rawB.key(solution));
        brought.push_back(id);
        added++;
      } else {
        left.insert(keysB[ofB]);
        outcome_.notMerged++;
      }
    }
    const std::size_t removed = gone.empty() ? 0 : A.removeSolutionsIf([&](std::size_t, const Solution& s) {
      return gone.contains(s.getId());
    });
    if (results) {
      A.takeResultsFrom(B);
      moveResults(A, rebaser, item.subject);
    }
    if (added != 0 || !fuller.empty() || results) {
      A.setSolutionsWithRotations(only ? B.getSolutionsWithRotations()
                                       : A.getSolutionsWithRotations() ||
                                             B.getSolutionsWithRotations());
    }
    if (added != 0) {
      raiseCounts(A, item.subject);
    }
    if (brought.empty()) {
      outcome_.solutions.erase(d_.ids_.problems[p]);
    }
    // the list must hold A's (those kept) and B's (those that could be moved)
    United u{p, symmetry, {}};
    if (!only) {
      u.expected = keysA;
    }
    for (const MergeKey& key : keysB) {
      if (!left.contains(key)) {
        u.expected.push_back(key);
      }
    }
    std::sort(u.expected.begin(), u.expected.end());
    u.expected.erase(std::unique(u.expected.begin(), u.expected.end()), u.expected.end());
    united_.push_back(std::move(u));

    changedProblems_.insert(p);
    what_ |= kChangeSolutions;
    outcome_.added.solutions += added;
    outcome_.replaced.solutions += removed;
    return {};
  }

  // ---- problems ----

  [[nodiscard]] bool problemUidUsed(std::uint64_t uid, unsigned int but) const {
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      if (p != but && pa_.getProblem(p).getUid() == uid) {
        return true;
      }
    }
    return false;
  }

  // B's problem `q` as a problem of A: its shapes, colors and rod set by
  // A's numbers, its solutions and what its solve left moved to A's
  // hotspots. `replaces`: the problem of A it takes the place of, whose
  // solution ids it counts on from. `ids`: the ids its solutions get.
  [[nodiscard]] Result<Problem> problemOfB(unsigned int q, const Problem* replaces,
                                           const std::string& subject, std::vector<Id>& ids,
                                           std::vector<std::pair<std::uint64_t, MergeKey>>& checks) {
    const Problem& B = pb_.getProblem(q);
    Problem problem = B;
    (void)problem.removeSolutionsIf([](std::size_t, const Solution&) { return true; });
    if (replaces != nullptr) {
      problem.countOnFrom(*replaces);
    }
    if (!problem.remapShapes(shapes_) || !problem.remapColors(colors_) ||
        !problem.remapRodSet(rodSets_)) {
      return notApplied(subject + " names a part of " + plan_.otherName + " that was not taken");
    }
    for (const unsigned int color : colorsOnlyA_) {
      problem.allowPlacement(pa_, color + 1, color + 1);
    }
    if (B.getNumberOfSavedSolutions() > 0 || !B.getPending().empty()) {
      alignHotspots(problem);
    }
    SolutionRebaser rebaser(pb_, B, pa_, problem);
    SolutionKeyer rawB(pb_, B, SolutionSymmetry{});
    for (unsigned int s = 0; s < B.getNumberOfSavedSolutions(); s++) {
      const Solution& solution = B.getSavedSolution(s);
      if (std::optional<Solution> at = moved(rebaser, solution)) {
        const std::uint64_t id = problem.adoptSolution(std::move(*at));
        checks.emplace_back(id, rawB.key(solution));
        ids.push_back(id);
      } else {
        outcome_.notMerged++;
      }
    }
    moveResults(problem, rebaser, subject);
    return problem;
  }

  // B's problem `q` added at the end of A's: under its own uid, or as a
  // copy beside A's (`beside`), a problem of its own.
  [[nodiscard]] Result<void> addProblem(const MergeItem& item, unsigned int q, bool beside) {
    const unsigned int place = pa_.getNumberOfProblems();
    std::vector<Id> ids;
    std::vector<std::pair<std::uint64_t, MergeKey>> checks;
    Result<Problem> problem = problemOfB(q, nullptr, item.subject, ids, checks);
    if (!problem) {
      return std::unexpected(problem.error());
    }
    if (beside || (problem->getUid() != 0 && problemUidUsed(problem->getUid(), place))) {
      problem->renewUid();
      problem->setHistory({});
      // a paused sliding or stacking search is named by the uid: the copy
      // has none of its own to carry on
      if ((sliding::isSliding(pa_) || stacking::isStacking(pa_)) &&
          problem->getSolveState() == ProblemState::Solving) {
        problem->makeUnknown();
      }
    }
    if (const auto name = preview_.names.find(item.key); name != preview_.names.end()) {
      problem->setName(name->second);
    }
    // (the game the file has of it: none, the file does not have it yet)
    problem->setPlayState({});
    d_.touchAppendedProblem();
    (void)pa_.appendProblem(std::move(*problem));
    const Id id = d_.newId();
    d_.ids_.problems.push_back(id);
    takenProblems_.push_back(Taken{place, q, true});
    if (!checks.empty()) {
      solutionChecks_[{place, q}] = std::move(checks);
    }
    changedProblems_.insert(place);
    what_ |= kChangeProblems | (ids.empty() ? 0U : kChangeSolutions);
    outcome_.added.problems++;
    outcome_.added.solutions += ids.size();
    outcome_.problems.push_back(id);
    if (!ids.empty()) {
      outcome_.solutions[id] = std::move(ids);
    }
    if (const auto game = gamesB_.find(b_.problemIds()[q]); game != gamesB_.end()) {
      setGame(place, game->second);
      outcome_.added.games++;
    }
    return {};
  }

  // B's problem `q` in the place of A's `p`, whose definition differs: its
  // definition, its results and its solutions; A's id stays.
  [[nodiscard]] Result<void> replaceProblem(const MergeItem& item, unsigned int p, unsigned int q,
                                            const Kids& kids) {
    Problem& A = pa_.getProblem(p);
    std::vector<Id> ids;
    std::vector<std::pair<std::uint64_t, MergeKey>> checks;
    Result<Problem> problem = problemOfB(q, &A, item.subject, ids, checks);
    if (!problem) {
      return std::unexpected(problem.error());
    }
    // B's problem under B's uid, unless that names another problem here or
    // none at all
    if (problem->getUid() == 0 || problemUidUsed(problem->getUid(), p)) {
      problem->setUid(A.getUid());
      problem->setHistory(A.getHistory());
    }
    // the Solver settings have an item of their own
    if (kids.settings && choice(*kids.settings) != MergeChoice::TakeB) {
      problem->setSolverOptions(A.getSolverOptions());
    }
    problem->setPlayState(A.getPlayState());
    const std::size_t removed = A.getNumberOfSavedSolutions();
    d_.touchProblem(p);
    d_.endSession(p);
    A = std::move(*problem);
    takenProblems_.push_back(Taken{p, q, true});
    if (!checks.empty()) {
      solutionChecks_[{p, q}] = std::move(checks);
    }
    changedProblems_.insert(p);
    what_ |= kChangeProblems | kChangeSolutions;
    outcome_.replaced.problems++;
    outcome_.replaced.solutions += removed;
    outcome_.added.solutions += ids.size();
    if (!ids.empty()) {
      outcome_.solutions[d_.ids_.problems[p]] = std::move(ids);
    }
    return {};
  }

  // The game of A's problem at `place` (the file writes it in the problem's
  // element: the problem is told as changed).
  void setGame(unsigned int place, const PlayGame& game) {
    const Id problem = d_.ids_.problems[place];
    d_.touchGame(problem);
    d_.play_[problem] = game;
    d_.playSends_++;
    changedProblems_.insert(place);
    what_ |= kChangeProblems;
    outcome_.games.push_back(problem);
  }

  [[nodiscard]] Result<void> problemItem(const MergeItem& item) {
    const MergeItemData& data = plan_.data[item.key];
    const MergeChoice c = choice(item);
    if (item.status == MergeStatus::OnlyA) {
      return {};
    }
    if (item.status == MergeStatus::OnlyB) {
      return c == MergeChoice::Add ? addProblem(item, data.placeB, false) : Result<void>{};
    }
    const unsigned int p = data.placeA;
    const unsigned int q = data.placeB;
    const Kids kids = kids_.contains(item.key) ? kids_.at(item.key) : Kids{};
    if (c == MergeChoice::KeepBoth) {
      if (Result<void> r = addProblem(item, q, true); !r) {
        return r;
      }
    }
    const Problem& B = pb_.getProblem(q);
    if (c == MergeChoice::TakeB && data.contentDiffers) {
      if (Result<void> r = replaceProblem(item, p, q, kids); !r) {
        return r;
      }
    } else {
      Problem& A = pa_.getProblem(p);
      if (c == MergeChoice::TakeB && A.getName() != B.getName()) {
        d_.touchProblemSettings(p);
        A.setName(B.getName());
        changedProblems_.insert(p);
        what_ |= kChangeProblems;
        outcome_.replaced.problems++;
      } else if (c == MergeChoice::TakeB) {
        // (its settings alone differ: their own item's)
        outcome_.replaced.problems++;
      }
      if (kids.settings && choice(*kids.settings) == MergeChoice::TakeB &&
          A.getSolverOptions() != B.getSolverOptions()) {
        d_.touchProblemSettings(p);
        A.setSolverOptions(B.getSolverOptions());
        changedProblems_.insert(p);
        what_ |= kChangeProblems;
      }
      if (kids.solutions) {
        if (Result<void> r = mergeSolutions(p, q, plan_.items[*kids.solutions], kids); !r) {
          return r;
        }
      }
    }
    if (kids.settings && choice(*kids.settings) == MergeChoice::TakeB) {
      outcome_.replaced.settings++;
    }
    if (kids.game) {
      const MergeItem& game = plan_.items[*kids.game];
      const MergeChoice g = choice(game);
      const auto theirs = gamesB_.find(b_.problemIds()[q]);
      if (theirs != gamesB_.end() && (adds(game) || g == MergeChoice::TakeB)) {
        const Id id = d_.ids_.problems[p];
        const auto mine = d_.play_.find(id);
        if (mine == d_.play_.end() || !(mine->second == theirs->second)) {
          setGame(p, theirs->second);
        }
        (g == MergeChoice::TakeB ? outcome_.replaced.games : outcome_.added.games)++;
      }
    }
    return {};
  }

  // ---- notes ----

  void notesItem(const MergeItem& item) {
    const MergeChoice c = choice(item);
    std::string text = pa_.getComment();
    bool popup = pa_.getCommentPopup();
    if (adds(item) || c == MergeChoice::TakeB) {
      text = pb_.getComment();
      popup = pb_.getCommentPopup();
      (c == MergeChoice::TakeB ? outcome_.replaced.notes : outcome_.added.notes)++;
    } else if (c == MergeChoice::Join) {
      text += "\n\nFrom " + plan_.otherName + ":\n" + pb_.getComment();
      outcome_.added.notes++;
    } else {
      return;
    }
    if (text == pa_.getComment() && popup == pa_.getCommentPopup()) {
      return;
    }
    d_.touchNotes();
    pa_.setComment(text);
    pa_.setCommentPopup(popup);
    what_ |= kChangeNotes;
  }

  // ---- verification ----

  // A's shape `a` has the cells of B's `b`, B's colors read by A's numbers.
  [[nodiscard]] Result<void> sameShape(unsigned int a, unsigned int b) const {
    if (a >= pa_.getNumberOfShapes() ||
        shapeContentKey(pa_.getShape(a)) != shapeContentKey(pb_.getShape(b), colors_)) {
      return notApplied("a shape does not have the cells it has in " + plan_.otherName);
    }
    // each color of its cells is B's color, or the one the list matched
    // with it at its place (a recolor)
    const Voxel& v = pb_.getShape(b);
    for (unsigned int i = 0; i < v.getXYZ(); i++) {
      if (!v.isEmpty(i) && v.getColor(i) != 0 && !sameColor(v.getColor(i) - 1)) {
        return notApplied("a shape does not have the colors it has in " + plan_.otherName);
      }
    }
    return {};
  }

  [[nodiscard]] bool sameColor(unsigned int ofB) const {
    if (ofB >= colors_.size() || colors_[ofB] >= pa_.colorNumber()) {
      return false;
    }
    // (the list's own match of two colors at one place: a recolor)
    return pa_.getColor(colors_[ofB]) == pb_.getColor(ofB) || recolored_.contains(ofB);
  }

  // A's problem is B's: the same text over the parts it names, each shape
  // with the same cells, the rod set with the same rules.
  [[nodiscard]] Result<void> sameProblem(const Taken& t) const {
    const Problem& A = pa_.getProblem(t.a);
    const Problem& B = pb_.getProblem(t.b);
    // The names of the parts: A's by their places, B's by the places they
    // have in A now. A color only one puzzle had when the list was made is
    // named by none where A's own problem is compared (its rules for it are
    // no part of a problem both have); a problem taken whole is compared
    // with B's rules for B's colors too.
    DefinitionNames namesA;
    DefinitionNames namesB;
    const auto name = [](const PlaceMap& map, std::size_t ofA, std::vector<std::uint64_t>& a,
                         std::vector<std::uint64_t>& b) {
      for (std::size_t i = 0; i < ofA; i++) {
        a.push_back(i);
      }
      for (std::size_t j = 0; j < map.size(); j++) {
        b.push_back(map[j] != kNoPlace ? map[j] : ofA + j);
      }
    };
    name(shapes_, pa_.getNumberOfShapes(), namesA.shapes, namesB.shapes);
    name(colors_, pa_.colorNumber(), namesA.colors, namesB.colors);
    name(rodSets_, pa_.rodSetCount(), namesA.rodSets, namesB.rodSets);
    for (const unsigned int c : colorsOnlyA_) {
      namesA.colors[c] = kNoName;
    }
    for (std::size_t j = 0; j < colors_.size(); j++) {
      const bool onlyB = plan_.maps.colors[j] == kNoPlace;
      if (colors_[j] == kNoPlace || (onlyB && !t.whole)) {
        namesB.colors[j] = kNoName;
        if (colors_[j] != kNoPlace) {
          namesA.colors[colors_[j]] = kNoName;
        }
      }
    }
    if (problemDefinitionText(pa_, A, namesA) != problemDefinitionText(pb_, B, namesB)) {
      return notApplied(problemWords(t.a) + " is not the problem it is in " + plan_.otherName);
    }
    for (const unsigned int j : shapesNamed(B)) {
      if (j >= shapes_.size() || shapes_[j] == kNoPlace) {
        return notApplied(problemWords(t.a) + " names a shape that was not taken");
      }
      if (Result<void> r = sameShape(shapes_[j], j); !r) {
        return r;
      }
    }
    for (const std::uint32_t rule : B.getColorConstraints()) {
      for (const unsigned int c : {rule >> 16, rule & 0xFFFFU}) {
        if (namesB.colors.size() > c && namesB.colors[c] != kNoName && !sameColor(c)) {
          return notApplied(problemWords(t.a) + " has color rules of other colors");
        }
      }
    }
    if (B.rodSetValid(pb_)) {
      stacking::RodSet theirs = pb_.getRodSet(B.getRodSetId());
      if (!A.rodSetValid(pa_)) {
        return notApplied(problemWords(t.a) + " lost its rod set");
      }
      // (added under another name where A used its name)
      theirs.name = pa_.getRodSet(A.getRodSetId()).name;
      if (!(theirs == pa_.getRodSet(A.getRodSetId()))) {
        return notApplied(problemWords(t.a) + " stands on a rod set with other rules");
      }
    }
    return {};
  }

  Document& d_;
  Puzzle& pa_;
  const Document& b_;
  const Puzzle& pb_;
  const MergePlan& plan_;
  const MergePreview& preview_;

  // Where B's parts stand in A: the plan's maps, and the parts added.
  PlaceMap shapes_;
  PlaceMap colors_;
  PlaceMap rodSets_;
  std::map<int, int> pictures_;  // B's picture ids to A's
  std::set<int> picturesBrought_;
  std::vector<unsigned int> colorsOnlyA_;
  std::map<Id, PlayGame> gamesB_;
  std::map<std::uint32_t, Kids> kids_;
  std::set<unsigned int> recolored_;  // B's colors the list matched with another RGB of A's
  unsigned int problemsA_;            // A's problems before the merge

  // what changed, by place
  std::set<unsigned int> changedShapes_;
  std::set<unsigned int> changedProblems_;
  bool allProblems_ = false;  // a color was added: every problem got its rule
  std::uint32_t what_ = 0;
  MergeOutcome outcome_;

  // what verify() checks
  std::vector<std::pair<unsigned int, unsigned int>> takenShapes_;  // (A's place, B's)
  std::vector<Taken> takenProblems_;
  // by (A's problem, B's): each solution taken (its id in A) and its key in B
  std::map<std::pair<unsigned int, unsigned int>, std::vector<std::pair<std::uint64_t, MergeKey>>>
      solutionChecks_;
  std::vector<United> united_;
};

Result<MergeOutcome> Document::applyMerge(const Document& other, const MergePlan& plan,
                                          const MergeChoices& choices) {
  if (Result<void> r = checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  if (other.solving()) {
    return fail(Errc::InvalidState,
                "a problem of " + plan.otherName + " is being solved: pause it first");
  }
  if (grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  if (plan.refusal) {
    return fail(Errc::InvalidState, *plan.refusal);
  }
  if (plan.revisionA != revision_ || plan.revisionB != other.revision()) {
    return fail(Errc::InvalidState, "The puzzle changed since the list was made: make it again");
  }
  // the choices as the dry run resolves them: what a taken item needs comes
  // with it
  Result<MergePreview> preview = mergePreview(plan, choices);
  if (!preview) {
    return std::unexpected(preview.error());
  }
  // a choice that the needs of another overrule is refused, not overruled
  for (const auto& [key, choice] : choices.byItem) {
    if (preview->resolved.at(key) == choice) {
      continue;
    }
    std::string why;
    for (const MergeItem& needer : plan.items) {
      const MergeChoice c = preview->resolved.at(needer.key);
      if ((c == MergeChoice::Add || c == MergeChoice::TakeB || c == MergeChoice::KeepBoth) &&
          std::ranges::find(needer.needs, key) != needer.needs.end()) {
        why = ": " + needer.subject + " is taken from " + plan.otherName + " and needs it";
        break;
      }
    }
    return fail(Errc::InvalidArgument,
                plan.items[key].subject + " (item " + std::to_string(key) + ") cannot be " +
                    std::string(toString(choice)) + why);
  }

  MergeApplier merge(*this, other, plan, *preview);
  if (Result<void> r = merge.check(); !r) {
    return std::unexpected(r.error());
  }
  StepGuard g(*this, "Merge " + inQuotes(plan.otherName));
  // (a failure from here on leaves the step uncommitted: its guard puts
  // back what was changed)
  if (Result<void> r = merge.apply(); !r) {
    return std::unexpected(r.error());
  }
  if (Result<void> r = merge.verify(); !r) {
    return std::unexpected(r.error());
  }
  merge.report();
  MergeOutcome outcome = std::move(merge.outcome());
  outcome.summary = preview->summary;
  // (whatever it changed it saved first: a part of the step)
  outcome.changed = !open_->parts.empty();
  if (outcome.changed) {
    open_->merge = Step::Merge{plan.otherName, outcome.solutions};
  }
  g.commit(merge.what());
  return outcome;
}

}  // namespace sl::app
