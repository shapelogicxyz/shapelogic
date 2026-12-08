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
// What the kinds of puzzle need of their own:
// - Sliding. A start or a goal names its piece by the piece's place, in a
//   byte, and the boards stand above the pieces. Once shapes or problems
//   came or changed, the puzzle is put in order as after any sliding edit
//   (Document::syncSliding: the boards above the pieces, numbered by place,
//   the parts following the starts and goals), the maps following the
//   shapes to their new places (slidingOrder), and what each problem is
//   must be the same after it as before. That no start or goal passes the
//   255th place is checked before anything changes (slidingPlaces; the list
//   offers no such choice). A piece replaced by one of other cells takes
//   A's starts and goals of it that are not the piece as B draws it
//   (sliding::dropChangedStamps, as an edit of the piece does); a board
//   replaced by one of other cells leaves A's problems on it the starts and
//   goals that fit at the same cells (sliding::applyBoardEdit, as a problem
//   given another board keeps them): both as the list and the dry run said.
// - Stacking. A rod set replaced gives A's problems on it stacks of the new
//   rod count (stacking::syncMaps) and takes their counts.
// - A paused sliding or stacking search is in the cache folder under a name
//   made of the problem's uid and definition (searchNameOf); the merge moves
//   no folder, and says in its notes where a paused problem's name is no
//   longer the one its search was saved under.
#include "shapelogic/app/document.h"
#include "shapelogic/app/document_internal.h"
#include "shapelogic/app/list_words.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/app/merge_unrecognized.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/grid/shape_image.h"
#include "shapelogic/grid/tray_border.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/puzzle_image.h"
#include "shapelogic/model/slide_marks.h"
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

// The shapes a sliding problem has a start or a goal of.
std::set<unsigned int> marksOf(const Problem& problem) {
  std::set<unsigned int> out;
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
  MergeApplier(Document& a, const Document& b, const MergePlan& plan, const MergePreview& preview,
               const MergeChoices& choices)
      : d_(a),
        reconcileAlone_(choices.reconcileAlone),
        keepA_(choices.keepUnrecognizedA),
        keepB_(choices.keepUnrecognizedB),
        pa_(*a.puzzle_),
        b_(b),
        pb_(b.puzzle()),
        plan_(plan),
        preview_(preview),
        shapes_(plan.maps.shapes),
        colors_(plan.maps.colors),
        rodSets_(plan.maps.rodSets),
        pairedShapes_(plan.maps.shapes),
        pairedRodSets_(plan.maps.rodSets),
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
    return slidingPlaces();
  }

  // The merge itself, inside the command's step. An error leaves the step
  // to its guard, which puts back what was changed.
  [[nodiscard]] Result<void> apply() {
    // what names A's parts, and their lines of saved states, before any
    // change (reconcileIdentity)
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      const Voxel& v = pa_.getShape(i);
      ownShapeA_.push_back(v.getUid() != 0 && v.getUid() != io::placeMadeShapeUid(v, i));
      historyShapeA_.push_back(v.getHistory());
    }
    for (unsigned int p = 0; p < problemsA_; p++) {
      ownProblemA_.push_back(pa_.getProblem(p).getUid() != 0 &&
                             !io::problemUidIsPlaceMade(pa_, p));
      historyProblemA_.push_back(pa_.getProblem(p).getHistory());
    }
    if (!keepA_) {
      leaveOutA();
    }
    // the names the saved searches of A's paused problems go by
    if (searchInCache()) {
      for (unsigned int p = 0; p < problemsA_; p++) {
        if (pa_.getProblem(p).getSolveState() == ProblemState::Solving) {
          pausedNames_[p] = searchNameOf(pa_, pa_.getProblem(p));
        }
      }
    }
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
    // what no targeted snapshot holds: a color or a rod set added, a rod
    // set replaced, a sliding puzzle put in order
    const bool whole = slidingSync_ ||
                       std::ranges::any_of(plan_.items, [this](const MergeItem& item) {
                         return ((item.section == MergeSection::Colors ||
                                  item.section == MergeSection::RodSets) &&
                                 adds(item)) ||
                                (item.section == MergeSection::RodSets &&
                                 choice(item) == MergeChoice::TakeB);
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
    if (slidingSync_) {
      if (Result<void> r = slidingOrder(); !r) {
        return r;
      }
    }
    if (keepB_) {
      bringB();
    }
    // what the user sees changed (a change makes the step); then the
    // identities, in that step, where it is made
    visible_ = !d_.open_->parts.empty();
    if (visible_ || reconcileAlone_) {
      reconcileIdentity();
    }
    searchNotes();
    return {};
  }

  // Whether the merge changed anything the user sees: the uids and the
  // histories alone make no step of the app's.
  [[nodiscard]] bool visible() const { return visible_; }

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
    for (const auto& [a, b] : takenRodSets_) {
      if (a >= pa_.rodSetCount() || !(pa_.getRodSet(a) == pb_.getRodSet(b))) {
        return notApplied("a rod set does not have the rules it has in " + plan_.otherName);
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

  // What the command tells of its change (lastChange_'s lists): no problem
  // moved or went, and no shape but on the sliding grid, so the lists name
  // all that changed.
  void report() {
    if (listsMoved_) {
      // shapes moved in the list: the lists themselves changed, and name no
      // part (Document::syncSliding left them empty)
      return;
    }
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

  // A sliding or stacking search is kept in the cache folder of the
  // computer that ran it, under a name of the problem's (searchNameOf).
  [[nodiscard]] bool searchInCache() const {
    return sliding::isSliding(pa_) || stacking::isStacking(pa_);
  }

  // On the sliding grid, before anything changes: whether the merge adds or
  // changes shapes or problems, after which the puzzle is put in order
  // (slidingOrder), and that the shapes as they will then stand (A's, then
  // those added, the boards above the pieces) leave every piece with a
  // start or a goal among the first 255, where a mark can name it. The list
  // offers no choice that does not (its slidingRoom): one made otherwise is
  // refused here.
  [[nodiscard]] Result<void> slidingPlaces() {
    if (!sliding::isSliding(pa_)) {
      return {};
    }
    struct Standing {
      bool board = false;
      bool marked = false;
      std::string subject;
    };
    std::vector<Standing> list;
    list.reserve(pa_.getNumberOfShapes() + pb_.getNumberOfShapes());
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      list.push_back({sliding::isStartGoalShape(&pa_.getShape(i)), false,
                      "Shape " + sliding::shapeLabel(pa_, i)});
    }
    // where B's shapes stand once added, before the boards move up
    PlaceMap ofB = plan_.maps.shapes;
    for (const MergeItem& item : plan_.items) {
      const MergeItemData& data = plan_.data[item.key];
      const MergeChoice c = choice(item);
      if (item.section == MergeSection::Shapes && adds(item)) {
        ofB[data.placeB] = static_cast<unsigned int>(list.size());
        list.push_back({sliding::isStartGoalShape(&pb_.getShape(data.placeB)), false,
                        item.subject + " of " + plan_.otherName});
        slidingSync_ = true;
      } else if (item.section == MergeSection::Shapes && c == MergeChoice::TakeB) {
        // (a board is a board in both: the list pairs no board with a piece)
        if (list[data.placeA].board != sliding::isStartGoalShape(&pb_.getShape(data.placeB))) {
          return notOfThese();
        }
        slidingSync_ = slidingSync_ || data.contentDiffers || list[data.placeA].board;
      } else if (item.section == MergeSection::Problems &&
                 (adds(item) || (c == MergeChoice::TakeB && data.contentDiffers))) {
        slidingSync_ = true;
      }
    }
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      for (const unsigned int shape : marksOf(pa_.getProblem(p))) {
        if (shape < list.size()) {
          list[shape].marked = true;
        }
      }
    }
    for (const MergeItem& item : plan_.items) {
      const MergeItemData& data = plan_.data[item.key];
      if (item.section != MergeSection::Problems ||
          !(adds(item) || (choice(item) == MergeChoice::TakeB && data.contentDiffers))) {
        continue;
      }
      for (const unsigned int shape : marksOf(pb_.getProblem(data.placeB))) {
        if (shape < ofB.size() && ofB[shape] < list.size()) {
          list[ofB[shape]].marked = true;
        }
      }
    }
    const unsigned int boards = static_cast<unsigned int>(
        std::ranges::count_if(list, [](const Standing& s) { return s.board; }));
    unsigned int place = boards;
    for (const Standing& shape : list) {
      if (shape.board) {
        continue;
      }
      if (shape.marked && place >= SlideMarks::kMaxMark) {
        return fail(Errc::InvalidArgument,
                    shape.subject + " has a start or a goal and would stand past the 255th "
                                    "place in the list, where a shape can have none");
      }
      place++;
    }
    return {};
  }

  // What each sliding problem is, by the shapes' ids (which follow the
  // shapes through the list): its board, its pieces and their counts, its
  // starts and goals, how many solutions it holds and its state.
  [[nodiscard]] std::string slidingText() const {
    const auto id = [this](unsigned int shape) {
      return shape < d_.ids_.shapes.size() ? std::to_string(d_.ids_.shapes[shape])
                                           : std::string("?");
    };
    std::string out;
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      const Problem& problem = pa_.getProblem(p);
      out += "problem on " + (problem.resultValid() ? id(problem.getResultId()) : "none") + ":";
      for (const Part& part : problem.getParts()) {
        out += " " + id(part.shapeId) + "x" + std::to_string(part.min) + "-" +
               std::to_string(part.max);
      }
      const SlideMarks& marks = problem.slideMarks();
      for (const bool goal : {false, true}) {
        out += goal ? " goals" : " starts";
        for (std::size_t i = 0; i < marks.size(goal); i++) {
          const unsigned int mark = marks.get(i, goal);
          out += " " + (mark == 0 ? std::string("-") : id(mark - 1));
        }
      }
      out += " solutions " + std::to_string(problem.getNumberOfSavedSolutions()) + " state " +
             std::to_string(static_cast<int>(problem.getSolveState())) + "\n";
    }
    return out;
  }

  // The sliding puzzle put in order once shapes or problems came or
  // changed, as after any sliding edit (Document::syncSliding): the boards
  // above the pieces, numbered by place, the problems' parts following
  // their starts and goals. The shapes change places with it, and what the
  // merge knows by place follows them. Nothing else may change: every
  // problem is after it what it was before (slidingText), or the merge is
  // not applied.
  [[nodiscard]] Result<void> slidingOrder() {
    const std::vector<Id> before = d_.ids_.shapes;
    const std::string was = slidingText();
    d_.syncSliding();
    if (slidingText() != was) {
      return notApplied("the boards could not be put above the pieces with every problem left "
                        "as it was");
    }
    std::map<Id, unsigned int> now;
    for (unsigned int i = 0; i < d_.ids_.shapes.size(); i++) {
      now[d_.ids_.shapes[i]] = i;
    }
    const auto moved = [&](unsigned int place) { return now.at(before[place]); };
    for (PlaceMap* map : {&shapes_, &pairedShapes_}) {
      for (unsigned int& place : *map) {
        if (place != kNoPlace) {
          place = moved(place);
        }
      }
    }
    for (auto& [a, b] : takenShapes_) {
      a = moved(a);
    }
    std::set<unsigned int> changed;
    for (const unsigned int place : changedShapes_) {
      changed.insert(moved(place));
    }
    changedShapes_ = std::move(changed);
    listsMoved_ = true;
    what_ |= kChangeShapes | kChangeProblems;
    return {};
  }

  // Where a paused sliding or stacking problem no longer goes by the name
  // its search was saved under, the notes say so: Continue starts over
  // there (Document::continueStartsOver says it first), and the merge
  // moved no folder.
  void searchNotes() {
    if (!searchInCache()) {
      return;
    }
    std::set<unsigned int> theirs;
    for (const auto& [p, q] : pausedFromB_) {
      theirs.insert(p);
      const Problem& problem = pa_.getProblem(p);
      if (problem.getSolveState() == ProblemState::Solving &&
          searchNameOf(pa_, problem) != searchNameOf(pb_, pb_.getProblem(q))) {
        outcome_.notes.push_back(problemWords(p) + ": the search paused in " + plan_.otherName +
                                 " is saved under another name than the problem has here: "
                                 "Continue starts over");
      }
    }
    for (const auto& [p, name] : pausedNames_) {
      const Problem& problem = pa_.getProblem(p);
      if (!theirs.contains(p) && problem.getSolveState() == ProblemState::Solving &&
          searchNameOf(pa_, problem) != name) {
        outcome_.notes.push_back(problemWords(p) +
                                 ": its paused search is saved under the name the problem had "
                                 "before the merge (its pieces moved in the list): Continue "
                                 "starts over; undo the merge to carry the search on");
      }
    }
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
      colorsAdded_.push_back(data.placeB);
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
    if (!keepB_) {
      v->setExtraAttributes({});
    }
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
        // (a sliding board keeps "sg:<n>:" before the user's part of its name;
        // its place among the boards gives it its number, slidingOrder)
        if (sliding::isSliding(pa_)) {
          sliding::setStartGoalUserName(v->get(), name->second);
        } else {
          (*v)->setName(name->second);
        }
      }
      d_.touchAppendedShape();
      const unsigned int place = pa_.addShape(std::move(*v));
      d_.ids_.shapes.push_back(d_.newId());
      shapes_[data.placeB] = place;
      if (pairedShapes_[data.placeB] == kNoPlace) {
        pairedShapes_[data.placeB] = place;
      }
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
    (*v)->setExtraAttributes(unitedExtras(was.getExtraAttributes(), (*v)->getExtraAttributes()));
    // (a disc of another size is another piece to a stacking problem)
    const bool differs = data.contentDiffers || was.getDiskSize() != (*v)->getDiskSize();
    if (!data.contentDiffers) {
      // the same cells: A's solutions stay where its hotspot puts them
      (*v)->setHotspot(was.getHx(), was.getHy(), was.getHz());
    }
    // A sliding board of other cells: the starts and goals of A's problems
    // on it are noted by cell, each cell staying the one with its
    // coordinates on the board as replaced.
    const bool slides = sliding::isSliding(pa_) && data.contentDiffers;
    std::optional<sliding::BoardEdit> refit;
    if (slides && sliding::isStartGoalShape(&was)) {
      const std::unique_ptr<Voxel> tagged = was.clone();
      refit = sliding::beginBoardEdit(pa_, data.placeA, *tagged);
      for (const unsigned int cell : refit->cells) {
        unsigned int x = 0;
        unsigned int y = 0;
        unsigned int z = 0;
        refit->moved.emplace_back();
        if (was.indexToXYZ(cell, &x, &y, &z) && x < (*v)->getX() && y < (*v)->getY() &&
            z < (*v)->getZ()) {
          refit->moved.back().push_back((*v)->getIndex(x, y, z));
        }
      }
    }
    d_.touchShape(data.placeA);
    (void)pa_.replaceShape(data.placeA, std::move(*v));
    takenShapes_.emplace_back(data.placeA, data.placeB);
    changedShapes_.insert(data.placeA);
    what_ |= kChangeShapes;
    outcome_.replaced.shapes++;
    if (refit) {
      // those that still fit stay, the others go (as the dry run said)
      const std::vector<unsigned int> lost = sliding::applyBoardEdit(pa_, *refit);
      if (!lost.empty()) {
        std::string pieces;
        for (const unsigned int piece : lost) {
          pieces += (pieces.empty() ? "" : ", ") + sliding::shapeLabel(pa_, piece);
        }
        outcome_.notes.push_back(item.subject + ": the starts and goals of " + pieces +
                                 " did not fit the board as replaced and were removed");
      }
      what_ |= kChangeProblems;
    } else if (slides) {
      // A piece of other cells: the starts and goals of it that are not the
      // piece as it is now go, as after an edit of the piece; none but
      // those the list named (MergeItemData::unmarks).
      std::vector<SlideMarks> marks;
      marks.reserve(problemsA_);
      for (unsigned int p = 0; p < problemsA_; p++) {
        marks.push_back(pa_.getProblem(p).slideMarks());
      }
      (void)sliding::dropChangedStamps(pa_, data.placeA);
      std::set<unsigned int> named;
      for (const std::uint32_t user : data.unmarks) {
        named.insert(plan_.data[user].placeA);
      }
      for (unsigned int p = 0; p < problemsA_; p++) {
        if (pa_.getProblem(p).slideMarks() == marks[p]) {
          continue;
        }
        if (!named.contains(p)) {
          return notApplied(problemWords(p) + " would lose starts or goals of " + item.subject +
                            " that the list did not name");
        }
        outcome_.notes.push_back(problemWords(p) + ": its starts and goals of " + item.subject +
                                 " were removed (they are not the piece as " + plan_.otherName +
                                 " has it)");
        what_ |= kChangeProblems;
      }
    }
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
    const MergeItemData& data = plan_.data[item.key];
    if (choice(item) == MergeChoice::TakeB) {
      // in place: its name and its rules
      stacking::RodSet& mine = pa_.getRodSet(data.placeA);
      const stacking::RodSet& theirs = pb_.getRodSet(data.placeB);
      stacking::RodSet renamed = mine;
      renamed.name = theirs.name;
      const bool rules = !(renamed == theirs);
      mine = theirs;
      takenRodSets_.emplace_back(data.placeA, data.placeB);
      what_ |= kChangeRodSets;
      outcome_.replaced.rodSets++;
      if (!rules) {
        return;
      }
      // A's problems on it were solved under the rules as they were: their
      // stacks get the rods of the new ones (none is lost: a rod past the
      // count stays while it holds discs), their solutions stay, their
      // counts go (the preview said so)
      for (unsigned int p = 0; p < problemsA_; p++) {
        Problem& problem = pa_.getProblem(p);
        if (!problem.rodSetValid(pa_) || problem.getRodSetId() != data.placeA) {
          continue;
        }
        d_.endSession(p);
        d_.touchProblem(p);
        stacking::syncMaps(pa_, problem);
        problem.definitionChanged();
        changedProblems_.insert(p);
        what_ |= kChangeProblems | kChangeSolutions;
      }
      return;
    }
    if (!adds(item)) {
      return;
    }
    stacking::RodSet rodSet = pb_.getRodSet(data.placeB);
    if (const auto name = preview_.names.find(item.key); name != preview_.names.end()) {
      rodSet.name = name->second;
    }
    rodSets_[data.placeB] = pa_.addRodSet(rodSet);
    if (pairedRodSets_[data.placeB] == kNoPlace) {
      pairedRodSets_[data.placeB] = rodSets_[data.placeB];
    }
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
  // (with B's unrecognized data where the user keeps it)
  [[nodiscard]] std::optional<Solution> moved(SolutionRebaser& rebaser,
                                              const Solution& solution) const {
    std::optional<Solution> at =
        rebaser.needed() ? rebaser.rebased(solution) : std::optional<Solution>(solution);
    if (at) {
      at->preserved() = keepB_ ? solution.preserved() : PreservedXml{};
    }
    return at;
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
        // (what of it A's copy holds that this version does not read stays)
        at->preserved() = unitedKept(A.getSavedSolution(ofA).preserved(), at->preserved());
        A.removeSolution(ofA);
        const std::uint64_t id = A.adoptSolution(std::move(*at), ofA);
        checks.emplace_back(id, rawB.key(solution));
        brought.push_back(id);
        outcome_.added.takeAparts++;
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
      if (A.getSolveState() == ProblemState::Solving) {
        pausedFromB_.emplace_back(p, q);
      }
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
    if (!keepB_) {
      problem.preserved() = PreservedXml{};
    }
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
    if (problem->getSolveState() == ProblemState::Solving) {
      pausedFromB_.emplace_back(place, q);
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
    // what A's holds that this version does not read stays (unless left out)
    problem->preserved() = unitedKept(A.preserved(), problem->preserved());
    // the Solver settings have an item of their own
    if (kids.settings && choice(*kids.settings) != MergeChoice::TakeB) {
      problem->setSolverOptions(A.getSolverOptions());
    }
    problem->setPlayState(A.getPlayState());
    if (problem->getSolveState() == ProblemState::Solving) {
      pausedFromB_.emplace_back(p, q);
    }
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

  // A color of B added brings its rules into the problems both puzzles
  // have: A's problem `p` gets, for each such color, the rules B's `q` has
  // for it, in place of the one rule every problem is given with a new
  // color (colorItem). A's problem had no rule for the color and no cell of
  // its shapes is of it, so nothing a solve found changes; the list made
  // again finds the two problems' rules the same. (A problem taken whole
  // from B has B's rules already; the step holds the whole puzzle when a
  // color is added.)
  void bringRules(unsigned int p, unsigned int q) {
    Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    for (const unsigned int j : colorsAdded_) {
      const unsigned int here = colors_[j];
      std::vector<std::uint32_t> given;
      for (const std::uint32_t rule : A.getColorConstraints()) {
        if (rule >> 16 == here || (rule & 0xFFFFU) == here) {
          given.push_back(rule);
        }
      }
      for (const std::uint32_t rule : given) {
        A.disallowPlacement(pa_, (rule >> 16) + 1, (rule & 0xFFFFU) + 1);
      }
      for (const std::uint32_t rule : B.getColorConstraints()) {
        const unsigned int piece = rule >> 16;
        const unsigned int cell = rule & 0xFFFFU;
        if ((piece != j && cell != j) || piece >= colors_.size() || cell >= colors_.size() ||
            colors_[piece] == kNoPlace || colors_[cell] == kNoPlace) {
          continue;  // (a rule with a color that was not taken stays there)
        }
        A.allowPlacement(pa_, colors_[piece] + 1, colors_[cell] + 1);
      }
    }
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
    if (!(c == MergeChoice::TakeB && data.contentDiffers)) {
      bringRules(p, q);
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

  // ---- identity ----

  [[nodiscard]] bool shapeUidUsed(std::uint64_t uid, unsigned int but) const {
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      if (i != but && pa_.getShape(i).getUid() == uid) {
        return true;
      }
    }
    return false;
  }

  // One uid for each part both puzzles have, and every part of the merged
  // puzzle with a uid of its own, none twice: nothing the user sees (a uid
  // is no part of the list, which pairs what is the same in all the user
  // sees whatever its uids), but what lets the next merge of these copies
  // pair the parts by their uids. A part keeps A's uid where that names it
  // (more than the hash of its place and content, which a file without
  // uids gives: io::placeMadeShapeUid, io::problemUidIsPlaceMade); where it
  // does not and B's does, A's takes B's, unless another part here has it.
  // A paused problem goes by the uid its saved search is named for: B's
  // where B's position came, else its own. The lines of saved states
  // (`was`) of the two are united (unitedHistory: A's first, then B's it
  // lacks, at most io::kMaxHistory): the merged part comes from both, so
  // both lines are its past, which a later three-way merge reads; A's first
  // since the merge goes into A, and the order stays one a second merge of
  // the same B leaves as it is. Each change is in the merge's step and told
  // as no change (no part of the lists of what changed, nor of the edit
  // counts: the unsaved-changes digests leave uids and histories out).
  // ---- the unrecognized data (merge_unrecognized.h) ----

  // A's, all of it, removed before anything of B's comes in.
  void leaveOutA() {
    if (!pa_.preserved().empty()) {
      d_.touchNotes();
      pa_.preserved() = PreservedXml{};
    }
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      if (!pa_.getShape(i).getExtraAttributes().empty()) {
        d_.touchShape(i);
        pa_.getShape(i).setExtraAttributes({});
      }
    }
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      const Problem& problem = pa_.getProblem(p);
      bool solutions = false;
      for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
        solutions = solutions || !problem.getSavedSolution(s).preserved().empty();
      }
      if (solutions) {
        d_.touchProblem(p);
      } else if (!problem.preserved().empty()) {
        d_.touchProblemSettings(p);
      } else {
        continue;
      }
      Problem& cleared = pa_.getProblem(p);
      cleared.preserved() = PreservedXml{};
      for (unsigned int s = 0; s < cleared.getNumberOfSavedSolutions(); s++) {
        cleared.getSavedSolution(s).preserved() = PreservedXml{};
      }
    }
  }

  // B's where it stood: the puzzle's, and that of each shape and problem
  // both have (what B's parts and solutions taken bring came with them).
  void bringB() {
    PreservedXml top = unitedKept(pa_.preserved(), pb_.preserved());
    if (top.attributes.size() != pa_.preserved().attributes.size() ||
        top.children.size() != pa_.preserved().children.size()) {
      d_.touchNotes();
      pa_.preserved() = std::move(top);
    }
    for (unsigned int j = 0; j < pb_.getNumberOfShapes(); j++) {
      const unsigned int i = pairedShapes_[j];
      if (plan_.maps.shapes[j] == kNoPlace || i == kNoPlace) {
        continue;
      }
      const ExtraAttributes& mine = pa_.getShape(i).getExtraAttributes();
      ExtraAttributes united = unitedExtras(mine, pb_.getShape(j).getExtraAttributes());
      if (united.size() != mine.size()) {
        d_.touchShape(i);
        pa_.getShape(i).setExtraAttributes(std::move(united));
      }
    }
    for (const MergeItem& item : plan_.items) {
      if (item.section != MergeSection::Problems || item.status == MergeStatus::OnlyA ||
          item.status == MergeStatus::OnlyB) {
        continue;
      }
      const unsigned int p = plan_.data[item.key].placeA;
      const PreservedXml& mine = pa_.getProblem(p).preserved();
      PreservedXml united = unitedKept(mine, pb_.getProblem(plan_.data[item.key].placeB).preserved());
      if (united.attributes.size() != mine.attributes.size() ||
          united.children.size() != mine.children.size()) {
        d_.touchProblemSettings(p);
        pa_.getProblem(p).preserved() = std::move(united);
      }
    }
  }

  void reconcileIdentity() {
    // the shapes both have: B's place, A's (where it stands now)
    for (unsigned int j = 0; j < pb_.getNumberOfShapes(); j++) {
      const unsigned int was = plan_.maps.shapes[j];
      const unsigned int i = pairedShapes_[j];
      if (was == kNoPlace || i == kNoPlace) {
        continue;
      }
      const Voxel& theirs = pb_.getShape(j);
      const Voxel& mine = pa_.getShape(i);
      const bool ownB = theirs.getUid() != 0 && theirs.getUid() != io::placeMadeShapeUid(theirs, j);
      std::uint64_t uid = mine.getUid();
      if ((uid == 0 || (!ownShapeA_[was] && ownB)) && theirs.getUid() != 0 &&
          !shapeUidUsed(theirs.getUid(), i)) {
        uid = theirs.getUid();
      }
      std::vector<std::uint64_t> history =
          unitedHistory(unitedHistory(mine.getHistory(), historyShapeA_[was]), theirs.getHistory());
      if (uid != mine.getUid() || history != mine.getHistory()) {
        d_.touchShape(i);
        Voxel& v = pa_.getShape(i);
        v.setUid(uid);
        v.setHistory(std::move(history));
      }
    }
    // the problems both have
    for (const MergeItem& item : plan_.items) {
      if (item.section != MergeSection::Problems || item.status == MergeStatus::OnlyA ||
          item.status == MergeStatus::OnlyB) {
        continue;
      }
      const unsigned int p = plan_.data[item.key].placeA;
      const unsigned int q = plan_.data[item.key].placeB;
      const Problem& theirs = pb_.getProblem(q);
      const Problem& mine = pa_.getProblem(p);
      const std::uint64_t ub = theirs.getUid();
      std::uint64_t uid = mine.getUid();
      if (mine.getSolveState() == ProblemState::Solving) {
        // (0 too: a search a version before uids saved is named without one)
        const bool fromB = std::ranges::find(pausedFromB_, std::pair{p, q}) != pausedFromB_.end();
        if (fromB && (ub == 0 || !problemUidUsed(ub, p))) {
          uid = ub;
        }
      } else {
        const bool ownB = ub != 0 && !io::problemUidIsPlaceMade(pb_, q);
        if ((uid == 0 || (!ownProblemA_[p] && ownB)) && ub != 0 && !problemUidUsed(ub, p)) {
          uid = ub;
        }
      }
      std::vector<std::uint64_t> history = unitedHistory(
          unitedHistory(mine.getHistory(), historyProblemA_[p]), theirs.getHistory());
      if (uid != mine.getUid() || history != mine.getHistory()) {
        d_.touchProblemSettings(p);
        Problem& problem = pa_.getProblem(p);
        problem.setUid(uid);
        problem.setHistory(std::move(history));
      }
    }
    // every part with a uid, none twice (as a file read gets them): a new
    // one where not, and no history (a part of its own)
    std::set<std::uint64_t> seen;
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      const std::uint64_t uid = pa_.getShape(i).getUid();
      if (uid != 0 && seen.insert(uid).second) {
        continue;
      }
      d_.touchShape(i);
      Voxel& v = pa_.getShape(i);
      do {
        v.renewUid();
      } while (seen.contains(v.getUid()));
      v.setHistory({});
      seen.insert(v.getUid());
    }
    seen.clear();
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      const Problem& problem = pa_.getProblem(p);
      const std::uint64_t uid = problem.getUid();
      // a paused problem keeps the uid its saved search goes by, 0 too
      if (problem.getSolveState() == ProblemState::Solving ||
          (uid != 0 && seen.insert(uid).second)) {
        seen.insert(uid);
        continue;
      }
      d_.touchProblemSettings(p);
      Problem& renewed = pa_.getProblem(p);
      do {
        renewed.renewUid();
      } while (seen.contains(renewed.getUid()));
      renewed.setHistory({});
      seen.insert(renewed.getUid());
    }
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
    // have in A now. A color only A has is named by none (its rules are no
    // part of a problem both have), and so is a color of B that was not
    // taken.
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
    // A problem taken whole names B's parts as they came (a shape or a rod
    // set added beside A's: the copy); A's own problem names the parts the
    // list matched B's with (A's shape, not the copy beside it).
    const PlaceMap& shapes = t.whole ? shapes_ : pairedShapes_;
    const PlaceMap& rodSets = t.whole ? rodSets_ : pairedRodSets_;
    name(shapes, pa_.getNumberOfShapes(), namesA.shapes, namesB.shapes);
    name(colors_, pa_.colorNumber(), namesA.colors, namesB.colors);
    name(rodSets, pa_.rodSetCount(), namesA.rodSets, namesB.rodSets);
    for (const unsigned int c : colorsOnlyA_) {
      namesA.colors[c] = kNoName;
    }
    // (a color of B that was added came with its rules: bringRules)
    for (std::size_t j = 0; j < colors_.size(); j++) {
      if (colors_[j] == kNoPlace) {
        namesB.colors[j] = kNoName;
      }
    }
    if (problemDefinitionText(pa_, A, namesA) != problemDefinitionText(pb_, B, namesB)) {
      return notApplied(problemWords(t.a) + " is not the problem it is in " + plan_.otherName);
    }
    for (const unsigned int j : shapesNamed(B)) {
      if (j >= shapes.size() || shapes[j] == kNoPlace) {
        return notApplied(problemWords(t.a) + " names a shape that was not taken");
      }
      if (Result<void> r = sameShape(shapes[j], j); !r) {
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
  bool reconcileAlone_;  // the identities reconciled even where nothing else changes
  bool keepA_;           // A's unrecognized data stays
  bool keepB_;           // B's comes in
  Puzzle& pa_;
  const Document& b_;
  const Puzzle& pb_;
  const MergePlan& plan_;
  const MergePreview& preview_;

  // Where B's parts stand in A: the plan's maps, and the parts added.
  PlaceMap shapes_;
  PlaceMap colors_;
  PlaceMap rodSets_;
  // The same, but for a shape or a rod set added beside A's (keep both):
  // there B's part stays with A's, which the list matched it with. What
  // A's own problems name, where B's taken whole name the copy.
  PlaceMap pairedShapes_;
  PlaceMap pairedRodSets_;
  std::vector<unsigned int> colorsAdded_;  // B's places of the colors added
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

  // sliding: shapes or problems come or change, so the puzzle is put in
  // order afterwards (slidingPlaces); the shapes moved in the list
  bool slidingSync_ = false;
  bool listsMoved_ = false;
  // the paused sliding and stacking problems: A's, with the names of their
  // searches before the merge; those whose position came from B's (A's, B's)
  std::map<unsigned int, std::uint64_t> pausedNames_;
  std::vector<std::pair<unsigned int, unsigned int>> pausedFromB_;

  // A's parts before the merge, by their places then: whether the uid
  // names the part, and the line of saved states (reconcileIdentity)
  std::vector<bool> ownShapeA_;
  std::vector<std::vector<std::uint64_t>> historyShapeA_;
  std::vector<bool> ownProblemA_;
  std::vector<std::vector<std::uint64_t>> historyProblemA_;
  bool visible_ = false;  // the merge changed what the user sees

  // what verify() checks
  std::vector<std::pair<unsigned int, unsigned int>> takenShapes_;  // (A's place, B's)
  std::vector<std::pair<unsigned int, unsigned int>> takenRodSets_;  // (A's place, B's)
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

  MergeApplier merge(*this, other, plan, *preview, choices);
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
  // (whatever it changed it saved first: a part of the step; the uids and
  // the histories reconciled alone are no change to tell)
  outcome.changed = merge.visible();
  if (outcome.changed) {
    open_->merge = Step::Merge{plan.otherName, outcome.solutions};
  }
  g.commit(merge.what());
  return outcome;
}

}  // namespace sl::app
