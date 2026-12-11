// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from src/lib/problem.cpp.

#include "shapelogic/model/problem.h"

#include "shapelogic/model/puzzle.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <random>
#include <set>
#include <span>
#include <utility>

namespace sl {

namespace {

// The stacks of a problem whose puzzle removed shape `removed`
// (stacking.cpp's retarget).
void retargetStacks(stacking::StackMap& map, unsigned int removed) {
  for (std::vector<stacking::DiskRef>& rod : map.rods) {
    std::erase_if(rod, [removed](const stacking::DiskRef& d) { return d.shapeId == removed; });
    for (stacking::DiskRef& d : rod) {
      if (d.shapeId > removed) {
        d.shapeId--;
      }
    }
  }
}

// The stacks of a problem whose puzzle swapped two shapes (swapIds).
void swapStackIds(stacking::StackMap& map, unsigned int a, unsigned int b) {
  for (std::vector<stacking::DiskRef>& rod : map.rods) {
    for (stacking::DiskRef& d : rod) {
      if (d.shapeId == a) {
        d.shapeId = b;
      } else if (d.shapeId == b) {
        d.shapeId = a;
      }
    }
  }
}

// Whether an assembly places any of its pieces from `from` up to `to`
// (not included): a part's copies are slots in a row, and a solution that
// places one past a lowered maximum no longer fits the problem. Every slot
// is asked, not only the last: a solution places a part's first copies,
// so one with two of six placed has its last slot free.
bool placesAny(const Assembly& assembly, unsigned int from, unsigned int to) {
  for (unsigned int i = from; i < to; i++) {
    if (assembly.isPlaced(i)) {
      return true;
    }
  }
  return false;
}

}  // namespace

Problem Problem::copyDefinition() const {
  // solutions, counts and the saved position are not copied, the problem is
  // unsolved; the name is left empty, the user gives a new one anyway
  Problem p;
  p.renewUid();
  p.parts_ = parts_;
  p.result_ = result_;
  p.goal_ = goal_;
  p.solverOptions_ = solverOptions_;
  p.colorConstraints_ = colorConstraints_;
  p.maxHoles_ = maxHoles_;
  p.rodSetId_ = rodSetId_;
  p.startMap_ = startMap_;
  p.goalMap_ = goalMap_;
  p.slideMarks_ = slideMarks_;
  p.preserved_ = preserved_;
  return p;
}

std::uint64_t newProblemUid() {
  // 64 random bits; never 0, which names a search saved before uids
  std::random_device rd;
  std::uint64_t uid = 0;
  while (uid == 0) {
    uid = (static_cast<std::uint64_t>(rd()) << 32) ^ rd();
  }
  return uid;
}

void Problem::renewUid() { uid_ = newProblemUid(); }

// ---- result and goal ------------------------------------------------------------

void Problem::setResultId(const Puzzle& puzzle, unsigned int shape) {
  SL_ASSERT(shape < puzzle.getNumberOfShapes());

  if (shape != result_) {
    removeAllSolutions();
    result_ = shape;
    slideMarks_.clear();
  }
}

void Problem::clearResult() {
  removeAllSolutions();
  result_ = kNoShape;
  slideMarks_.clear();
}

const Voxel& Problem::resultShape(const Puzzle& puzzle) const {
  return puzzle.getShape(getResultId());
}

void Problem::setGoalId(const Puzzle& puzzle, unsigned int shape) {
  SL_ASSERT(shape < puzzle.getNumberOfShapes());

  if (shape != goal_) {
    removeAllSolutions();
    goal_ = shape;
  }
}

void Problem::clearGoal() {
  removeAllSolutions();
  goal_ = kNoShape;
}

// ---- parts ----------------------------------------------------------------------

void Problem::removeShape(unsigned int idx) {
  if (result_ == idx) {
    // the solutions are placements in the result: without it no
    // take-apart, playback or export can read them (kept, they made
    // analyseStart fail an assertion)
    editProblem();
    clearResult();
  }

  if (goal_ == idx) {
    editProblem();
    goal_ = kNoShape;
  }

  // remove the shape from the parts
  setShapeMaximumUnchecked(idx, 0);

  // shapes above the removed one move down
  for (Part& part : parts_) {
    if (part.shapeId > idx) {
      part.shapeId--;
    }
  }

  if (result_ != kNoShape && result_ > idx) {
    result_--;
  }
  if (goal_ != kNoShape && goal_ > idx) {
    goal_--;
  }

  // the stacks drop the shape's discs and renumber those above it
  // (stacking::noteShapeRemoved)
  retargetStacks(startMap_, idx);
  retargetStacks(goalMap_, idx);
}

void Problem::exchangeShapes(unsigned int shapeId1, unsigned int shapeId2) {
  if (result_ == shapeId1) {
    result_ = shapeId2;
  } else if (result_ == shapeId2) {
    result_ = shapeId1;
  }

  if (goal_ == shapeId1) {
    goal_ = shapeId2;
  } else if (goal_ == shapeId2) {
    goal_ = shapeId1;
  }

  for (Part& part : parts_) {
    if (part.shapeId == shapeId1) {
      part.shapeId = static_cast<unsigned short>(shapeId2);
    } else if (part.shapeId == shapeId2) {
      part.shapeId = static_cast<unsigned short>(shapeId1);
    }
  }

  // stacking::noteShapeSwap
  swapStackIds(startMap_, shapeId1, shapeId2);
  swapStackIds(goalMap_, shapeId1, shapeId2);
}

void Problem::dropShapesFrom(unsigned int numShapes) {
  if (result_ != kNoShape && result_ >= numShapes) {
    clearResult();
  }
  if (goal_ != kNoShape && goal_ >= numShapes) {
    clearGoal();
  }
  for (std::size_t part = parts_.size(); part-- > 0;) {
    if (parts_[part].shapeId >= numShapes) {
      setShapeMaximumUnchecked(parts_[part].shapeId, 0);
    }
  }
  // the original never copied a problem into another puzzle: discs of
  // shapes it does not have go off the rods
  for (stacking::StackMap* map : {&startMap_, &goalMap_}) {
    for (std::vector<stacking::DiskRef>& rod : map->rods) {
      std::erase_if(rod, [numShapes](const stacking::DiskRef& d) { return d.shapeId >= numShapes; });
    }
  }
}

// ---- a problem taken into another puzzle ------------------------------------------

namespace {

// Whether `map` has a place for part `i`.
bool mapped(std::span<const unsigned int> map, unsigned int i) {
  return i < map.size() && map[i] != kNoShape;
}

bool stacksMapped(const stacking::StackMap& stacks, std::span<const unsigned int> map) {
  for (const std::vector<stacking::DiskRef>& rod : stacks.rods) {
    for (const stacking::DiskRef& d : rod) {
      if (!mapped(map, d.shapeId)) {
        return false;
      }
    }
  }
  return true;
}

}  // namespace

bool Problem::remapShapes(std::span<const unsigned int> map) {
  std::set<unsigned int> places;
  for (const Part& part : parts_) {
    // (a part's shape is 16 bits wide)
    if (!mapped(map, part.shapeId) || map[part.shapeId] > std::numeric_limits<unsigned short>::max() ||
        !places.insert(map[part.shapeId]).second) {
      return false;
    }
  }
  if ((result_ != kNoShape && !mapped(map, result_)) || (goal_ != kNoShape && !mapped(map, goal_)) ||
      !stacksMapped(startMap_, map) || !stacksMapped(goalMap_, map)) {
    return false;
  }
  SlideMarks marks = slideMarks_;
  if (!marks.remap(map)) {
    return false;
  }
  slideMarks_ = std::move(marks);
  for (Part& part : parts_) {
    part.shapeId = static_cast<unsigned short>(map[part.shapeId]);
  }
  if (result_ != kNoShape) {
    result_ = map[result_];
  }
  if (goal_ != kNoShape) {
    goal_ = map[goal_];
  }
  for (stacking::StackMap* stacks : {&startMap_, &goalMap_}) {
    for (std::vector<stacking::DiskRef>& rod : stacks->rods) {
      for (stacking::DiskRef& d : rod) {
        d.shapeId = map[d.shapeId];
      }
    }
  }
  return true;
}

bool Problem::remapColors(std::span<const unsigned int> map) {
  std::set<std::uint32_t> rules;
  for (const std::uint32_t rule : colorConstraints_) {
    const unsigned int piece = rule >> 16;
    const unsigned int result = rule & 0xFFFFU;
    if (piece >= map.size() || result >= map.size()) {
      continue;  // a rule of a color its puzzle does not have (a file's): it says nothing
    }
    if (!mapped(map, piece) || !mapped(map, result) || map[piece] > 0xFFFFU ||
        map[result] > 0xFFFFU) {
      return false;
    }
    rules.insert(map[piece] << 16 | map[result]);
  }
  colorConstraints_ = std::move(rules);
  return true;
}

bool Problem::remapRodSet(std::span<const unsigned int> map) {
  if (rodSetId_ == stacking::kNoRodSet) {
    return true;
  }
  if (!mapped(map, rodSetId_)) {
    return false;
  }
  rodSetId_ = map[rodSetId_];
  return true;
}

void Problem::eraseSolution(std::size_t s) {
  solutions_.erase(solutions_.begin() + static_cast<std::ptrdiff_t>(s));
  sortedBy_ = -1;
  touchSolutions();
}

void Problem::setShapeMinimum(const Puzzle& puzzle, unsigned int shape, unsigned int count) {
  SL_ASSERT(shape < puzzle.getNumberOfShapes());
  setShapeMinimumUnchecked(shape, count);
}

void Problem::setShapeMinimumUnchecked(unsigned int shape, unsigned int count) {
  SL_ASSERT(count <= kMaxPartCount);
  editProblem();

  unsigned int pieceIdx = 0;

  for (Part& part : parts_) {
    if (part.shapeId == shape) {
      part.min = static_cast<unsigned short>(count);
      if (part.min > part.max) {
        setShapeMaximumUnchecked(shape, count);
      }

      if (count > 0) {
        // drop the solutions that do not have the minimum of these pieces
        std::size_t s = 0;
        while (s < solutions_.size()) {
          if (!solutions_[s].getAssembly().isPlaced(pieceIdx + count - 1)) {
            eraseSolution(s);
          } else {
            s++;
          }
        }
      }

      return;
    }
    pieceIdx += part.max;
  }

  // the shape is not a part yet: add it
  if (count != 0) {
    const auto c = static_cast<unsigned short>(count);
    parts_.push_back(Part{static_cast<unsigned short>(shape), c, c, {}});

    // the new pieces are not placed in the solutions; they go after the
    // others (the original inserted them past the end, see the stage-2
    // handoff note)
    for (Solution& sol : solutions_) {
      sol.addNonPlacedPieces(pieceIdx, count);
    }
  }
}

void Problem::setShapeMaximum(const Puzzle& puzzle, unsigned int shape, unsigned int count) {
  SL_ASSERT(shape < puzzle.getNumberOfShapes());
  setShapeMaximumUnchecked(shape, count);
}

void Problem::setShapeMaximumUnchecked(unsigned int shape, unsigned int count) {
  SL_ASSERT(count <= kMaxPartCount);
  unsigned int pieceIdx = 0;

  for (std::size_t id = 0; id < parts_.size(); id++) {
    Part& part = parts_[id];
    if (part.shapeId == shape) {
      // remove the part
      if (count == 0) {
        editProblem();

        std::size_t s = 0;
        while (s < solutions_.size()) {
          if (placesAny(solutions_[s].getAssembly(), pieceIdx, pieceIdx + part.max)) {
            eraseSolution(s);
          } else {
            solutions_[s].removePieces(pieceIdx, part.max);
            s++;
          }
        }

        parts_.erase(parts_.begin() + static_cast<std::ptrdiff_t>(id));
        trimStacks();
        return;
      }

      if (count > part.max) {
        // more pieces: add unplaced ones
        editProblem();

        for (Solution& sol : solutions_) {
          sol.addNonPlacedPieces(pieceIdx + part.max, count - part.max);
        }
      } else if (count < part.max) {
        // fewer pieces: solutions that use more than the new maximum go, the
        // others lose unplaced pieces
        editProblem();

        std::size_t s = 0;
        while (s < solutions_.size()) {
          if (placesAny(solutions_[s].getAssembly(), pieceIdx + count, pieceIdx + part.max)) {
            eraseSolution(s);
          } else {
            solutions_[s].removePieces(pieceIdx + count, part.max - count);
            s++;
          }
        }
      }

      part.max = static_cast<unsigned short>(count);
      if (part.max < part.min) {
        setShapeMinimumUnchecked(shape, count);
      }

      trimStacks();
      return;
    }
    pieceIdx += part.max;
  }

  if (count != 0) {
    parts_.push_back(Part{static_cast<unsigned short>(shape), 0,
                          static_cast<unsigned short>(count), {}});

    for (Solution& sol : solutions_) {
      sol.addNonPlacedPieces(pieceIdx, count);
    }
  }
  trimStacks();
}

// ---- stacking ------------------------------------------------------------------

bool Problem::rodSetValid(const Puzzle& puzzle) const { return rodSetId_ < puzzle.rodSetCount(); }

void Problem::trimStacks() {
  // A disc whose copy is beyond its shape's count is off the rods; so is
  // one of a shape that is no part (the original also dropped discs of
  // shapes past the puzzle's, which have no part either).
  for (stacking::StackMap* map : {&startMap_, &goalMap_}) {
    for (std::vector<stacking::DiskRef>& rod : map->rods) {
      std::erase_if(rod, [this](const stacking::DiskRef& d) {
        return d.instance >= getShapeMaximum(d.shapeId);
      });
    }
  }
}

unsigned int Problem::getShapeMinimum(unsigned int shape) const {
  for (const Part& part : parts_) {
    if (part.shapeId == shape) {
      return part.min;
    }
  }
  return 0;
}

unsigned int Problem::getShapeMaximum(unsigned int shape) const {
  for (const Part& part : parts_) {
    if (part.shapeId == shape) {
      return part.max;
    }
  }
  return 0;
}

bool Problem::usesShape(unsigned int shape) const {
  if (result_ == shape || goal_ == shape) {
    return true;
  }
  return std::any_of(parts_.begin(), parts_.end(),
                     [shape](const Part& p) { return p.shapeId == shape; });
}

unsigned int Problem::getPartIdForShape(unsigned int shapeId) const {
  for (std::size_t i = 0; i < parts_.size(); i++) {
    if (parts_[i].shapeId == shapeId) {
      return static_cast<unsigned int>(i);
    }
  }
  SL_ASSERT_MSG(false, "the shape is not a part of the problem");
  return 0;
}

const Voxel& Problem::partShape(const Puzzle& puzzle, unsigned int partId) const {
  SL_ASSERT(partId < parts_.size());
  return puzzle.getShape(parts_[partId].shapeId);
}

void Problem::exchangeParts(unsigned int partId1, unsigned int partId2) {
  SL_ASSERT(partId1 < parts_.size());
  SL_ASSERT(partId2 < parts_.size());

  if (partId1 == partId2) {
    return;
  }

  if (partId1 > partId2) {
    std::swap(partId1, partId2);
  }

  unsigned int p1Start = 0;
  unsigned int p2Start = 0;

  for (unsigned int i = 0; i < partId1; i++) {
    p1Start += parts_[i].max;
  }
  for (unsigned int i = 0; i < partId2; i++) {
    p2Start += parts_[i].max;
  }

  const unsigned int p1Count = parts_[partId1].max;
  const unsigned int p2Count = parts_[partId2].max;

  // only neighboring parts can be exchanged
  SL_ASSERT(p1Start + p1Count == p2Start);

  std::swap(parts_[partId1], parts_[partId2]);

  /* the target position of each involved piece; while it is not 0, 1, 2, ...
   * pieces have to be exchanged */
  std::vector<unsigned int> pos(p1Count + p2Count);

  for (unsigned int i = 0; i < p1Count; i++) {
    pos[i] = p2Count + i;
  }
  for (unsigned int i = 0; i < p2Count; i++) {
    pos[p1Count + i] = i;
  }

  for (unsigned int i = 0; i + 1 < p1Count + p2Count; i++) {
    if (pos[i] != i) {
      // find i
      unsigned int j = i + 1;
      while (j < p1Count + p2Count && pos[j] != i) {
        j++;
      }

      SL_ASSERT(j < p1Count + p2Count);

      for (Solution& sol : solutions_) {
        sol.exchangeShape(p1Start + i, p1Start + j);
      }
      for (TiltResult& tilt : otherTilts_) {
        for (TiltAssembly& kept : tilt.kept) {
          kept.assembly.exchangeShape(p1Start + i, p1Start + j);
        }
      }

      // pos[i] = i would follow, but that field is not looked at again
      pos[j] = pos[i];
    }
  }
  touchSolutions();
}

unsigned int Problem::getNumberOfPieces() const {
  unsigned int result = 0;
  for (const Part& part : parts_) {
    result += part.max;
  }
  return result;
}

unsigned int Problem::getPartIdToPieceId(unsigned int pieceId) const {
  unsigned int part = 0;
  while (part < parts_.size() && pieceId >= parts_[part].max) {
    pieceId -= parts_[part].max;
    part++;
  }
  SL_ASSERT(part < parts_.size());
  return part;
}

unsigned int Problem::getPartIndexToPieceId(unsigned int pieceId) const {
  unsigned int part = 0;
  while (part < parts_.size() && pieceId >= parts_[part].max) {
    pieceId -= parts_[part].max;
    part++;
  }
  SL_ASSERT(part < parts_.size());
  return pieceId;
}

// ---- colors --------------------------------------------------------------------

void Problem::allowPlacement(const Puzzle& puzzle, unsigned int pc, unsigned int res) {
  SL_ASSERT(pc <= puzzle.colorNumber());
  SL_ASSERT(res <= puzzle.colorNumber());

  if (pc == 0 || res == 0) {
    return;
  }

  colorConstraints_.insert((pc - 1) << 16 | (res - 1));
}

void Problem::disallowPlacement(const Puzzle& puzzle, unsigned int pc, unsigned int res) {
  SL_ASSERT(pc <= puzzle.colorNumber());
  SL_ASSERT(res <= puzzle.colorNumber());

  if (pc == 0 || res == 0) {
    return;
  }

  colorConstraints_.erase((pc - 1) << 16 | (res - 1));
}

bool Problem::placementAllowed(const Puzzle& puzzle, unsigned int pc, unsigned int res,
                               bool strict) const {
  SL_ASSERT(pc <= puzzle.colorNumber());
  SL_ASSERT(res <= puzzle.colorNumber());

  if (puzzle.colorNumber() == 0) {
    return true;
  }

  // strict: same color only; neutral only matches neutral
  if (strict) {
    return pc == res;
  }

  return pc == 0 || res == 0 || colorConstraints_.contains((pc - 1) << 16 | (res - 1));
}

// ---- groups ---------------------------------------------------------------------

void Problem::setPartGroup(unsigned int partId, unsigned short groupId, unsigned short count) {
  SL_ASSERT(partId < parts_.size());
  std::vector<PartGroup>& groups = parts_[partId].groups;

  for (std::size_t i = 0; i < groups.size(); i++) {
    if (groups[i].group == groupId) {
      // a new count, or count 0 removes the entry
      if (count != 0) {
        groups[i].count = count;
      } else {
        groups.erase(groups.begin() + static_cast<std::ptrdiff_t>(i));
      }
      return;
    }
  }

  // not there yet: add it, but never for group 0
  if (groupId != 0 && count != 0) {
    groups.push_back(PartGroup{groupId, count});
  }
}

unsigned short Problem::getNumberOfPartGroups(unsigned int partId) const {
  SL_ASSERT(partId < parts_.size());
  return static_cast<unsigned short>(parts_[partId].groups.size());
}

unsigned short Problem::getPartGroupId(unsigned int partId, unsigned int groupIdx) const {
  SL_ASSERT(partId < parts_.size());
  SL_ASSERT(groupIdx < parts_[partId].groups.size());
  return parts_[partId].groups[groupIdx].group;
}

unsigned short Problem::getPartGroupCount(unsigned int partId, unsigned int groupIdx) const {
  SL_ASSERT(partId < parts_.size());
  SL_ASSERT(groupIdx < parts_[partId].groups.size());
  return parts_[partId].groups[groupIdx].count;
}

// ---- solving state --------------------------------------------------------------

void Problem::editProblem() {
  // the solutions may lose pieces or go (setShapeMinimum / Maximum,
  // exchangeParts): the list is read as changed
  touchSolutions();
  // what the other tilts found was these pieces' as they were
  otherTilts_.clear();
  if (state_ == ProblemState::Solving || state_ == ProblemState::Solved) {
    makeUnknown();
  }
}

void Problem::makeUnknown() {
  state_ = ProblemState::Unknown;
  assemblerState_.clear();
  assemblerVersion_.clear();
  numAssemblies_ = 0;
  numSolutions_ = 0;
  usedMs_ = 0;
  searched_ = 0;
  searchDepth_ = 0;
  triedApart_ = 0;
  slideGrid_ = 0;
  slideLevelMs_.clear();
  slideCut_ = {};
}

void Problem::definitionChanged() {
  editProblem();
  pending_.clear();
}

void Problem::takeResultsFrom(const Problem& from) {
  state_ = from.state_;
  numAssemblies_ = from.numAssemblies_;
  numSolutions_ = from.numSolutions_;
  assemblerState_ = from.assemblerState_;
  assemblerVersion_ = from.assemblerVersion_;
  usedMs_ = from.usedMs_;
  searched_ = from.searched_;
  searchDepth_ = from.searchDepth_;
  triedApart_ = from.triedApart_;
  slideGrid_ = from.slideGrid_;
  slideLevelMs_ = from.slideLevelMs_;
  slideCut_ = from.slideCut_;
  pending_ = from.pending_;
  otherTilts_ = from.otherTilts_;
}

bool Problem::sameResultsAs(const Problem& other) const {
  return state_ == other.state_ && numAssemblies_ == other.numAssemblies_ &&
         numSolutions_ == other.numSolutions_ && assemblerState_ == other.assemblerState_ &&
         assemblerVersion_ == other.assemblerVersion_ && usedMs_ == other.usedMs_ &&
         searched_ == other.searched_ && searchDepth_ == other.searchDepth_ &&
         triedApart_ == other.triedApart_ && slideGrid_ == other.slideGrid_ &&
         slideLevelMs_ == other.slideLevelMs_ && slideCut_ == other.slideCut_ &&
         pending_ == other.pending_ && otherTilts_ == other.otherTilts_;
}

bool Problem::raiseCounts(std::uint64_t assemblies, std::uint64_t solutions) {
  // (an unsolved problem has no counts, and an Unknown one's are gone)
  if (state_ != ProblemState::Solving && state_ != ProblemState::Solved) {
    return false;
  }
  const bool raised = numAssemblies_ < assemblies || numSolutions_ < solutions;
  numAssemblies_ = std::max(numAssemblies_, assemblies);
  numSolutions_ = std::max(numSolutions_, solutions);
  return raised;
}

std::vector<PendingAssembly> Problem::takePending() {
  std::vector<PendingAssembly> out;
  out.swap(pending_);
  return out;
}

void Problem::removeAllSolutions() {
  solutions_.clear();
  touchSolutions();
  sortedBy_ = -1;
  solutionsWithRotations_ = false;
  pending_.clear();
  otherTilts_.clear();
  assemblerState_.clear();
  state_ = ProblemState::Unsolved;
  numAssemblies_ = 0;
  numSolutions_ = 0;
  usedMs_ = 0;
  searched_ = 0;
  searchDepth_ = 0;
  triedApart_ = 0;
  slideGrid_ = 0;
  slideLevelMs_.clear();
  slideCut_ = {};
}

// ---- the other tilts ------------------------------------------------------------

namespace {

/// A tilt's place in kOtherTilts' order: straight first, then by `over`.
unsigned int tiltOrder(TiltSlope slope) { return slope.down == 0 ? 0 : slope.over; }

}  // namespace

const TiltResult* Problem::otherTilt(TiltSlope slope) const {
  for (const TiltResult& t : otherTilts_) {
    if (t.slope == slope) {
      return &t;
    }
  }
  return nullptr;
}

void Problem::setOtherTilt(TiltResult result) {
  auto at = otherTilts_.begin();
  while (at != otherTilts_.end() && tiltOrder(at->slope) < tiltOrder(result.slope)) {
    ++at;
  }
  if (at != otherTilts_.end() && at->slope == result.slope) {
    *at = std::move(result);
  } else {
    otherTilts_.insert(at, std::move(result));
  }
}

void Problem::clearOtherTilt(TiltSlope slope) {
  std::erase_if(otherTilts_, [slope](const TiltResult& t) { return t.slope == slope; });
}

// ---- solutions ------------------------------------------------------------------

Problem Problem::copyWithoutSolutions() {
  // moved aside and back, whatever the copy does: every other member is
  // copied by the compiler's copy, so one added later is copied too
  struct Aside {
    Problem& p;
    std::vector<Solution> solutions;
    std::vector<PendingAssembly> pending;
    std::vector<TiltResult> otherTilts;
    explicit Aside(Problem& problem)
        : p(problem),
          solutions(std::move(problem.solutions_)),
          pending(std::move(problem.pending_)),
          otherTilts(std::move(problem.otherTilts_)) {
      p.solutions_.clear();
      p.pending_.clear();
      p.otherTilts_.clear();
    }
    ~Aside() {
      p.solutions_ = std::move(solutions);
      p.pending_ = std::move(pending);
      p.otherTilts_ = std::move(otherTilts);
    }
    Aside(const Aside&) = delete;
    Aside& operator=(const Aside&) = delete;
  };
  const Aside aside(*this);
  return Problem(*this);
}

void Problem::swapButSolutions(Problem& other) {
  std::swap(*this, other);
  // and what goes with the solutions back to where it was
  std::swap(solutions_, other.solutions_);
  std::swap(nextSolutionId_, other.nextSolutionId_);
  std::swap(solutionsVersion_, other.solutionsVersion_);
  std::swap(sortedBy_, other.sortedBy_);
  std::swap(sortedUpTo_, other.sortedUpTo_);
  std::swap(pending_, other.pending_);
  std::swap(otherTilts_, other.otherTilts_);
}

void Problem::copySolutionsFrom(const Problem& from) {
  solutions_ = from.solutions_;
  nextSolutionId_ = from.nextSolutionId_;
  solutionsVersion_ = from.solutionsVersion_;
  sortedBy_ = from.sortedBy_;
  sortedUpTo_ = from.sortedUpTo_;
  pending_ = from.pending_;
  otherTilts_ = from.otherTilts_;
}

Problem Problem::takeSolveOut() {
  Problem was = copyWithoutSolutions();
  was.solutions_ = std::move(solutions_);
  was.pending_ = std::move(pending_);
  was.otherTilts_ = std::move(otherTilts_);
  // (moved from: emptied and counted as any drop of the list)
  removeAllSolutions();
  return was;
}

void Problem::setSavedSolutions(std::vector<Solution> list) {
  solutions_ = std::move(list);
  sortedBy_ = -1;
  sortedUpTo_ = 0;
  touchSolutions();
}

std::size_t Problem::solutionBytes() const {
  std::size_t bytes = 0;
  for (const Solution& s : solutions_) {
    bytes += s.byteEstimate();
  }
  for (const PendingAssembly& p : pending_) {
    bytes += sizeof(PendingAssembly) + p.assembly.placementCount() * sizeof(Placement);
  }
  for (const TiltResult& t : otherTilts_) {
    bytes += t.byteEstimate();
  }
  return bytes;
}

void Problem::addSolution(Assembly assm) { addSolution(std::move(assm), numAssemblies_); }

void Problem::addSolution(Assembly assm, std::uint64_t assemblyNumber) {
  SL_ASSERT(state_ == ProblemState::Solving);
  solutions_.emplace_back(std::move(assm), assemblyNumber);
  solutions_.back().setId(nextSolutionId_++);
  touchSolutions();
}

void Problem::addSolution(Assembly assm, Separation disasm, std::uint64_t assemblyNumber,
                          std::uint64_t solutionNumber, unsigned int pos) {
  SL_ASSERT(state_ == ProblemState::Solving);

  Solution sol(std::move(assm), assemblyNumber, std::move(disasm), solutionNumber);
  sol.setId(nextSolutionId_++);
  if (pos < solutions_.size()) {
    solutions_.insert(solutions_.begin() + pos, std::move(sol));
    sortedUpTo_ = std::min<std::size_t>(sortedUpTo_, pos);
  } else {
    solutions_.push_back(std::move(sol));
  }
  touchSolutions();
}

void Problem::addSolution(Assembly assm, SeparationInfo disasm, std::uint64_t assemblyNumber,
                          std::uint64_t solutionNumber, unsigned int pos) {
  SL_ASSERT(state_ == ProblemState::Solving);

  Solution sol(std::move(assm), assemblyNumber, std::move(disasm), solutionNumber);
  sol.setId(nextSolutionId_++);
  if (pos < solutions_.size()) {
    solutions_.insert(solutions_.begin() + pos, std::move(sol));
    sortedUpTo_ = std::min<std::size_t>(sortedUpTo_, pos);
  } else {
    solutions_.push_back(std::move(sol));
  }
  touchSolutions();
}

void Problem::addSolution(Assembly assm, Separation disasm, unsigned int pos) {
  addSolution(std::move(assm), std::move(disasm), numAssemblies_, numSolutions_, pos);
}

void Problem::addSolution(Assembly assm, SeparationInfo disasm, unsigned int pos) {
  addSolution(std::move(assm), std::move(disasm), numAssemblies_, numSolutions_, pos);
}

std::uint64_t Problem::adoptSolution(Solution solution, unsigned int pos) {
  const std::uint64_t id = nextSolutionId_++;
  solution.setId(id);
  solution.setDisassemblyStamp(0);
  if (pos < solutions_.size()) {
    solutions_.insert(solutions_.begin() + pos, std::move(solution));
    sortedUpTo_ = std::min<std::size_t>(sortedUpTo_, pos);
  } else {
    solutions_.push_back(std::move(solution));
  }
  touchSolutions();
  return id;
}

void Problem::assignSolutionIds() {
  for (Solution& s : solutions_) {
    if (s.getId() == 0) {
      s.setId(nextSolutionId_++);
    }
  }
  touchSolutions();
}

void Problem::setSolutionDisassembly(unsigned int sol, Separation disasm) {
  SL_ASSERT(sol < solutions_.size());
  solutions_[sol].setDisassembly(std::move(disasm));
  solutions_[sol].setDisassemblyStamp(nextSolutionId_++);
}

void Problem::removeSolution(unsigned int sol) {
  SL_ASSERT(sol < solutions_.size());
  solutions_.erase(solutions_.begin() + sol);
  touchSolutions();
  if (sol < sortedUpTo_) {
    sortedUpTo_--;
  }
}

Solution Problem::takeSolution(unsigned int sol) {
  SL_ASSERT(sol < solutions_.size());
  Solution taken = std::move(solutions_[sol]);
  removeSolution(sol);
  return taken;
}

std::size_t Problem::removeSolutionsIf(
    const std::function<bool(std::size_t index, const Solution& solution)>& gone) {
  const std::size_t n = solutions_.size();
  std::size_t kept = 0;
  std::size_t keptSorted = 0;  // of the first sortedUpTo_, which stay in order
  for (std::size_t i = 0; i < n; i++) {
    if (gone(i, solutions_[i])) {
      continue;
    }
    if (i < sortedUpTo_) {
      keptSorted++;
    }
    if (kept != i) {
      solutions_[kept] = std::move(solutions_[i]);
    }
    kept++;
  }
  if (kept == n) {
    return 0;
  }
  solutions_.erase(solutions_.begin() + static_cast<std::ptrdiff_t>(kept), solutions_.end());
  sortedUpTo_ = std::min(sortedUpTo_, keptSorted);
  touchSolutions();
  return n - kept;
}

namespace {

bool comp0Assembly(const Solution& s1, const Solution& s2) {
  return s1.getAssemblyNumber() < s2.getAssemblyNumber();
}

bool comp1Level(const Solution& s1, const Solution& s2) {
  return s1.getDisassemblyInfo() != nullptr && s2.getDisassemblyInfo() != nullptr &&
         s1.getDisassemblyInfo()->compare(*s2.getDisassemblyInfo()) < 0;
}

bool comp2Moves(const Solution& s1, const Solution& s2) {
  return s1.getDisassemblyInfo() != nullptr && s2.getDisassemblyInfo() != nullptr &&
         s1.getDisassemblyInfo()->sumMoves() < s2.getDisassemblyInfo()->sumMoves();
}

bool comp3Pieces(const Solution& s1, const Solution& s2) {
  return s1.getAssembly().comparePieces(s2.getAssembly()) > 0;
}

bool compUnsorted(const Solution& s1, const Solution& s2) {
  if (s1.getSolutionNumber() != s2.getSolutionNumber()) {
    return s1.getSolutionNumber() > s2.getSolutionNumber();
  }
  return s1.getAssemblyNumber() > s2.getAssemblyNumber();
}

bool compMovesDesc(const Solution& s1, const Solution& s2) {
  const Disassembly* d1 = s1.getDisassemblyInfo();
  const Disassembly* d2 = s2.getDisassemblyInfo();

  if (d1 == nullptr && d2 == nullptr) {
    return compUnsorted(s1, s2);
  }
  if (d1 == nullptr) {
    return false;
  }
  if (d2 == nullptr) {
    return true;
  }
  if (d1->sumMoves() != d2->sumMoves()) {
    return d1->sumMoves() > d2->sumMoves();
  }
  return compUnsorted(s1, s2);
}

bool compLevelDesc(const Solution& s1, const Solution& s2) {
  const Disassembly* d1 = s1.getDisassemblyInfo();
  const Disassembly* d2 = s2.getDisassemblyInfo();

  if (d1 == nullptr && d2 == nullptr) {
    return compUnsorted(s1, s2);
  }
  if (d1 == nullptr) {
    return false;
  }
  if (d2 == nullptr) {
    return true;
  }
  if (d1->compare(*d2) != 0) {
    return d1->compare(*d2) > 0;
  }
  return compUnsorted(s1, s2);
}

bool compRotationsDesc(const Solution& s1, const Solution& s2) {
  const Disassembly* d1 = s1.getDisassemblyInfo();
  const Disassembly* d2 = s2.getDisassemblyInfo();

  if (d1 == nullptr && d2 == nullptr) {
    return compUnsorted(s1, s2);
  }
  if (d1 == nullptr) {
    return false;
  }
  if (d2 == nullptr) {
    return true;
  }
  if (d1->sumRotations() != d2->sumRotations()) {
    return d1->sumRotations() > d2->sumRotations();
  }
  return compUnsorted(s1, s2);
}

}  // namespace

SolutionLess solutionSortOrder(int by) {
  switch (by) {
    case 0:
      return comp0Assembly;
    case 1:
      return comp1Level;
    case 2:
      return comp2Moves;
    case 3:
      return comp3Pieces;
    default:
      return nullptr;
  }
}

void Problem::sortSolutions(int by) {
  const SolutionLess less = solutionSortOrder(by);
  if (less == nullptr) {
    return;
  }
  std::stable_sort(solutions_.begin(), solutions_.end(), less);
  sortedBy_ = by;
  sortedUpTo_ = solutions_.size();
  touchSolutions();
}

void Problem::keepSolutionsSorted(int by) {
  const SolutionLess less = solutionSortOrder(by);
  if (less == nullptr) {
    return;
  }
  if (by != sortedBy_ || sortedUpTo_ > solutions_.size()) {
    sortSolutions(by);
    return;
  }
  /* each new one goes after the sorted ones it is not less than, as a
   * stable sort of the whole list would put it; a long tail is sorted and
   * merged instead */
  const std::size_t n = solutions_.size();
  const auto sortedEnd = solutions_.begin() + static_cast<std::ptrdiff_t>(sortedUpTo_);
  if (n - sortedUpTo_ > 64) {
    std::stable_sort(sortedEnd, solutions_.end(), less);
    std::inplace_merge(solutions_.begin(), sortedEnd, solutions_.end(), less);
  } else {
    for (std::size_t i = sortedUpTo_; i < n; i++) {
      const auto at = solutions_.begin() + static_cast<std::ptrdiff_t>(i);
      const auto to = std::upper_bound(solutions_.begin(), at, *at, less);
      std::rotate(to, at, at + 1);
    }
  }
  sortedUpTo_ = n;
  touchSolutions();
}

void Problem::sortSolutionsBySolverMethod(int method) {
  sortedBy_ = -1;
  touchSolutions();
  switch (method) {
    case 0:
      std::stable_sort(solutions_.begin(), solutions_.end(), compUnsorted);
      break;
    case 1:
      std::stable_sort(solutions_.begin(), solutions_.end(), compMovesDesc);
      break;
    case 2:
      std::stable_sort(solutions_.begin(), solutions_.end(), compLevelDesc);
      break;
    case 3:
      std::stable_sort(solutions_.begin(), solutions_.end(), compRotationsDesc);
      break;
    default:
      break;
  }
}

}  // namespace sl
