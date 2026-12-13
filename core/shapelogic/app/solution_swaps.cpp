// SPDX-License-Identifier: GPL-3.0-or-later
// The saved solutions that differ by a swap of similar pieces
// (solution_swaps.h). Every solution's pieces are hashed as a multiset; the
// hash less each set of 1 to `limit` of its pieces is a key, and two
// solutions that share a key are compared piece by piece before they are
// linked, so that a hash never decides. The keys of the solutions as they
// are stand in one table; the solutions turned are only looked up in it, so
// the memory is that of one side.
#include "shapelogic/app/solution_swaps.h"

#include "shapelogic/app/merge_keys.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

namespace sl::app {

namespace {

// One placed piece of a solution under a turn.
struct Entry {
  unsigned int part = 0;
  MergeKey form;
  // its place in the turned assembly (PieceForm::piece)
  unsigned int piece = 0;
  // the hash value of (part, form)
  std::uint64_t mix = 0;
};

bool sameForm(const Entry& a, const Entry& b) { return a.part == b.part && a.form == b.form; }

bool formBefore(const Entry& a, const Entry& b) {
  return std::tie(a.part, a.form) < std::tie(b.part, b.form);
}

// A solution's pieces under one turn: the placed ones sorted by part and
// form (the pieces of a part are interchangeable, so the order of their
// numbers says nothing), and the sum of their hash values.
struct Side {
  std::vector<Entry> entries;
  std::vector<unsigned int> unplaced;
  std::uint64_t hash = 0;
};

Side sideOf(const TurnedPieces& pieces, std::uint64_t hashMask) {
  Side side;
  side.entries.reserve(pieces.placed.size());
  for (const PieceForm& f : pieces.placed) {
    MergeHasher h;
    h.u64(f.part);
    h.u64(f.form.hi);
    h.u64(f.form.lo);
    const std::uint64_t mix = h.value().lo & hashMask;
    side.entries.push_back(Entry{f.part, f.form, f.piece, mix});
    side.hash += mix;
  }
  std::sort(side.entries.begin(), side.entries.end(), formBefore);
  side.unplaced = pieces.unplaced;
  // two solutions that leave out other pieces are never compared
  MergeHasher h;
  for (const unsigned int count : side.unplaced) {
    h.u64(count);
  }
  side.hash += h.value().lo & hashMask;
  return side;
}

// The pieces of `a` that do not lie as a piece of `b` does (their numbers
// in `a`, ascending): at most `limit`, each with a piece of `b` in its
// stead. None when more differ, or when the two leave out other pieces.
std::optional<std::vector<unsigned int>> differing(const Side& a, const Side& b,
                                                   unsigned int limit) {
  if (a.unplaced != b.unplaced) {
    return std::nullopt;
  }
  std::vector<unsigned int> onlyA;
  std::size_t onlyB = 0;
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < a.entries.size() || j < b.entries.size()) {
    if (i < a.entries.size() && j < b.entries.size() && sameForm(a.entries[i], b.entries[j])) {
      i++;
      j++;
      continue;
    }
    if (j == b.entries.size() ||
        (i < a.entries.size() && formBefore(a.entries[i], b.entries[j]))) {
      onlyA.push_back(a.entries[i++].piece);
    } else {
      onlyB++;
      j++;
    }
    if (onlyA.size() > limit || onlyB > limit) {
      return std::nullopt;
    }
  }
  if (onlyA.size() != onlyB) {
    return std::nullopt;
  }
  std::sort(onlyA.begin(), onlyA.end());
  return onlyA;
}

// The number of sets of 1 to `limit` (at most 3) of `pieces` pieces.
std::uint64_t setsOf(std::uint64_t pieces, unsigned int limit) {
  std::uint64_t sets = pieces;
  if (limit >= 2 && pieces >= 2) {
    sets += pieces * (pieces - 1) / 2;
  }
  if (limit >= 3 && pieces >= 3) {
    sets += pieces * (pieces - 1) / 2 * (pieces - 2) / 3;
  }
  return sets;
}

// Told apart from the keys of sets of another size.
constexpr std::uint64_t kSizeMix = 0x9E3779B97F4A7C15ULL;

// The keys of a side: its hash less the pieces of each set of 1 to `limit`
// of them. `more` is asked before the sets of each first piece; false ends
// the walk, and is returned.
template <class More, class F>
bool eachKey(const Side& side, unsigned int limit, const More& more, const F& f) {
  const std::vector<Entry>& e = side.entries;
  for (std::size_t a = 0; a < e.size(); a++) {
    if (!more()) {
      return false;
    }
    const std::uint64_t one = side.hash - e[a].mix;
    f(one + kSizeMix);
    for (std::size_t b = a + 1; b < e.size(); b++) {
      const std::uint64_t two = one - e[b].mix;
      f(two + 2 * kSizeMix);
      if (limit < 3) {
        continue;
      }
      for (std::size_t c = b + 1; c < e.size(); c++) {
        f(two - e[c].mix + 3 * kSizeMix);
      }
    }
  }
  return true;
}

// The keys of the solutions as they are, each with its solution: counted
// first, then put in, bucket by bucket in one array.
class KeyTable {
 public:
  explicit KeyTable(std::uint64_t entries)
      : shift_(64 - std::countr_zero(bucketsFor(entries))),
        starts_(bucketsFor(entries) + 2, 0),
        keys_(entries),
        solutions_(entries) {}

  void count(std::uint64_t key) { starts_[bucketOf(key) + 2]++; }

  // After the last count(): every bucket's first place.
  void counted() {
    for (std::size_t b = 2; b < starts_.size(); b++) {
      starts_[b] += starts_[b - 1];
    }
  }

  // As often for a key as it was counted.
  void put(std::uint64_t key, std::uint32_t solution) {
    const std::uint32_t at = starts_[bucketOf(key) + 1]++;
    keys_[at] = key;
    solutions_[at] = solution;
  }

  // The solutions put in with `key`.
  template <class F>
  void each(std::uint64_t key, const F& f) const {
    const std::size_t bucket = bucketOf(key);
    for (std::uint32_t at = starts_[bucket]; at < starts_[bucket + 1]; at++) {
      if (keys_[at] == key) {
        f(solutions_[at]);
      }
    }
  }

 private:
  // A power of two, at least 2: no more than two keys a bucket on average.
  static std::size_t bucketsFor(std::uint64_t entries) {
    return std::max<std::size_t>(2, std::bit_ceil(static_cast<std::size_t>(entries)) / 2);
  }
  [[nodiscard]] std::size_t bucketOf(std::uint64_t key) const {
    return static_cast<std::size_t>((key * 0xD6E8FEB86659FD93ULL) >> shift_);
  }

  int shift_;
  // bucket b's keys are at starts_[b] up to starts_[b + 1] (once all are put in)
  std::vector<std::uint32_t> starts_;
  std::vector<std::uint64_t> keys_;
  std::vector<std::uint32_t> solutions_;
};

// The most keys a table holds: its places are 32-bit numbers.
constexpr std::uint64_t kMostKeys = 0xFFFFFFFEULL;
// A solution of more pieces than this has more sets of two than that.
constexpr std::size_t kMostPieces = 65535;

// Which solutions are joined so far: each set is told by its first solution.
class Joined {
 public:
  explicit Joined(unsigned int n) : parent_(n) {
    for (unsigned int i = 0; i < n; i++) {
      parent_[i] = i;
    }
  }
  [[nodiscard]] unsigned int first(unsigned int s) {
    while (parent_[s] != s) {
      parent_[s] = parent_[parent_[s]];
      s = parent_[s];
    }
    return s;
  }
  void join(unsigned int a, unsigned int b) {
    a = first(a);
    b = first(b);
    parent_[std::max(a, b)] = std::min(a, b);
  }

 private:
  std::vector<unsigned int> parent_;
};

// Whether a turn shows a solution as in a mirror (SwapLink::mirrored).
class MirrorSeen {
 public:
  MirrorSeen(const Puzzle& puzzle, const Problem& problem) {
    // On the cube grid a result one cell thick along one axis, and only
    // one, is a flat layout (a tray). Thin along two axes it is a bar,
    // which has no plane to be seen in; other grids' cells have no such
    // axis to tell by.
    if (puzzle.getGridType().getType() != GridKind::Bricks || !problem.resultValid()) {
      return;
    }
    const Voxel& result = puzzle.getShape(problem.getResultId());
    const std::array<unsigned int, 3> size{result.boundX2() - result.boundX1(),
                                           result.boundY2() - result.boundY1(),
                                           result.boundZ2() - result.boundZ1()};
    if (std::ranges::count(size, 0U) == 1) {
      thin_ = static_cast<int>(std::ranges::find(size, 0U) - size.begin());
      result_ = &result;
    }
  }

  // A mirror of the grid shows the solution mirrored; a flat layout is
  // seen mirrored in its plane when the turn turns its thin axis round
  // and is no mirror, or keeps that axis and is one (a mirror across the
  // plane itself leaves the layout as it lies).
  [[nodiscard]] bool operator()(const SolutionTurn& turn) const {
    if (result_ == nullptr || turn.transformation == kTransformUndefined) {
      return turn.mirror;
    }
    std::array<double, 9> m{};
    result_->getTransformMatrix(turn.transformation, m.data());
    const auto at = static_cast<std::size_t>(thin_ * 3 + thin_);
    // (a turn of the result onto itself keeps its one thin axis)
    if (m[at] == 0) {
      return turn.mirror;
    }
    return turn.mirror != (m[at] < 0);
  }

 private:
  const Voxel* result_ = nullptr;
  int thin_ = 0;
};

bool comparable(const Puzzle& puzzle, const Problem& problem) {
  return !sliding::isSliding(puzzle) && !stacking::isStacking(puzzle) && problem.resultValid();
}

// A solution's sides under each turn; none where the turn gives no solution.
std::vector<std::optional<Side>> sidesOf(SolutionKeyer& keyer, const Solution& solution,
                                         std::uint64_t hashMask) {
  const PieceForms forms = keyer.pieceForms(solution);
  std::vector<std::optional<Side>> sides(forms.size());
  for (std::size_t t = 0; t < forms.size(); t++) {
    if (const std::optional<TurnedPieces>& turned = forms[t]) {
      sides[t] = sideOf(*turned, hashMask);
    }
  }
  return sides;
}

// The turn of `sides` under which the fewest pieces of `own` differ from
// it (the first of them), with those pieces; none when no turn leaves at
// most `limit`.
std::optional<std::pair<std::size_t, std::vector<unsigned int>>> closestTurn(
    const Side& own, const std::vector<std::optional<Side>>& sides, unsigned int limit) {
  std::optional<std::pair<std::size_t, std::vector<unsigned int>>> best;
  for (std::size_t t = 0; t < sides.size(); t++) {
    const std::optional<Side>& side = sides[t];
    if (!side) {
      continue;
    }
    std::optional<std::vector<unsigned int>> pieces = differing(own, *side, limit);
    if (pieces && (!best || pieces->size() < best->second.size())) {
      best.emplace(t, std::move(*pieces));
    }
  }
  return best;
}

}  // namespace

double swapComparisons(const Puzzle& puzzle, const Problem& problem, unsigned int limit) {
  if (!comparable(puzzle, problem)) {
    return 0;
  }
  std::uint64_t pieces = 0;
  for (unsigned int i = 0; i < problem.getNumberOfParts(); i++) {
    pieces += problem.getPartMaximum(i);
  }
  double sets = 0;
  double ofSize = 1;
  for (unsigned int size = 1; size <= limit && size <= pieces; size++) {
    ofSize = ofSize * static_cast<double>(pieces - size + 1) / size;
    sets += ofSize;
  }
  const SolutionKeyer keyer(puzzle, problem, solutionSymmetry(puzzle, problem));
  return static_cast<double>(problem.getNumberOfSavedSolutions()) *
         static_cast<double>(keyer.turns().size()) * sets;
}

Result<SwapGroups> findSwaps(const Puzzle& puzzle, const Problem& problem, unsigned int limit,
                             const StopToken& stop,
                             const std::function<void(double)>& progress) {
  return detail::findSwapsHashed(puzzle, problem, limit, ~std::uint64_t{0}, stop, progress);
}

Result<SwapGroups> findSwapsInOrder(const Puzzle& puzzle, const Problem& problem,
                                    unsigned int limit, std::span<const unsigned int> order,
                                    const StopToken& stop,
                                    const std::function<void(double)>& progress) {
  return detail::findSwapsHashed(puzzle, problem, limit, ~std::uint64_t{0}, stop, progress, order);
}

// Below, a solution is told by its place in the order taken (`listed`
// gives its place in the list), and the answer names the list's places.
Result<SwapGroups> detail::findSwapsHashed(const Puzzle& puzzle, const Problem& problem,
                                           unsigned int limit, std::uint64_t hashMask,
                                           const StopToken& stop,
                                           const std::function<void(double)>& progress,
                                           std::span<const unsigned int> order) {
  if (limit != 2 && limit != 3) {
    return fail(Errc::InvalidArgument, "the number of pieces that may differ is 2 or 3, not " +
                                           std::to_string(limit));
  }
  const auto stopped = [] {
    return fail(Errc::InvalidState, "the comparison of the solutions was stopped");
  };
  if (stop.stopRequested()) {
    return stopped();
  }
  const unsigned int n = problem.getNumberOfSavedSolutions();
  std::vector<unsigned int> listed(n);
  if (order.empty()) {
    for (unsigned int s = 0; s < n; s++) {
      listed[s] = s;
    }
  } else {
    std::vector<char> seen(n, 0);
    bool each = order.size() == n;
    for (std::size_t s = 0; s < order.size() && each; s++) {
      each = order[s] < n && seen[order[s]] == 0;
      if (each) {
        seen[order[s]] = 1;
        listed[s] = order[s];
      }
    }
    if (!each) {
      return fail(Errc::InvalidArgument,
                  "the order of the solutions must name each of the " + std::to_string(n) +
                      " once");
    }
  }
  const auto solutionAt = [&problem, &listed](unsigned int s) -> const Solution& {
    return problem.getSavedSolution(listed[s]);
  };
  SwapGroups out;
  if (!comparable(puzzle, problem)) {
    for (unsigned int s = 0; s < n; s++) {
      out.groups.push_back({listed[s]});
    }
    return out;
  }
  const MirrorSeen mirrorSeen(puzzle, problem);

  SolutionKeyer keyer(puzzle, problem, solutionSymmetry(puzzle, problem));
  const std::vector<SolutionTurn> turns = keyer.turns();

  // The solutions as they are. One that no longer fits the pieces is
  // compared with none.
  std::vector<Side> own(n);
  std::vector<char> compared(n, 0);
  std::uint64_t keys = 0;
  for (unsigned int s = 0; s < n; s++) {
    if (stop.stopRequested()) {
      return stopped();
    }
    const Solution& solution = solutionAt(s);
    if (!keyer.fits(solution)) {
      continue;
    }
    const PieceForms forms = keyer.pieceForms(solution);
    if (!forms.front()) {
      continue;
    }
    own[s] = sideOf(*forms.front(), hashMask);
    compared[s] = 1;
    if (own[s].entries.size() <= kMostPieces) {
      keys += setsOf(own[s].entries.size(), limit);
    }
    if (own[s].entries.size() > kMostPieces || keys > kMostKeys) {
      return fail(Errc::Unsupported,
                  "too many solutions and pieces to compare: more than 4 thousand million sets of "
                  "pieces");
    }
  }

  // Their keys, each with its solution.
  const auto untilStopped = [&stop] { return !stop.stopRequested(); };
  KeyTable table(keys);
  for (unsigned int s = 0; s < n; s++) {
    if (compared[s] != 0 &&
        !eachKey(own[s], limit, untilStopped, [&table](std::uint64_t key) { table.count(key); })) {
      return stopped();
    }
  }
  table.counted();
  for (unsigned int s = 0; s < n; s++) {
    if (compared[s] != 0 && !eachKey(own[s], limit, untilStopped, [&table, s](std::uint64_t key) {
          table.put(key, s);
        })) {
      return stopped();
    }
  }

  // Each solution under every turn, looked up in the table: a solution
  // found there that is like it is joined with it. The solutions are taken
  // group by group, a group's first before those found like it, and those
  // found like one solution in the list's order: so a link leads to the
  // first by the fewest steps, and which link a solution gets depends on
  // the list alone, not on the hash values.
  Joined joined(n);
  std::vector<std::pair<unsigned int, unsigned int>> links;
  std::vector<char> reached(n, 0);
  // the look-up that last compared a solution: once for each is enough
  std::vector<std::uint64_t> lookedUp(n, 0);
  std::uint64_t lookUp = 0;
  std::vector<unsigned int> queue;
  queue.reserve(n);
  unsigned int done = 0;
  unsigned int told = 0;
  for (unsigned int start = 0; start < n; start++) {
    if (compared[start] == 0 || reached[start] != 0) {
      continue;
    }
    reached[start] = 1;
    queue.push_back(start);
    while (done < queue.size()) {
      const unsigned int u = queue[done];
      const auto firstFound = static_cast<std::ptrdiff_t>(queue.size());
      const std::vector<std::optional<Side>> sides =
          sidesOf(keyer, solutionAt(u), hashMask);
      for (const std::optional<Side>& side : sides) {
        if (!side) {
          continue;
        }
        lookUp++;
        const auto found = [&](std::uint32_t i) {
          if (i == u || lookedUp[i] == lookUp) {
            return;
          }
          lookedUp[i] = lookUp;
          if (joined.first(i) == joined.first(u) || !differing(own[i], *side, limit)) {
            return;
          }
          joined.join(i, u);
          links.emplace_back(i, u);
          // (a solution reached before and not joined yet: one that is like
          // this one turned, though this one is not like it turned)
          if (reached[i] == 0) {
            reached[i] = 1;
            queue.push_back(i);
          }
        };
        if (!eachKey(*side, limit, untilStopped,
                     [&table, &found](std::uint64_t key) { table.each(key, found); })) {
          return stopped();
        }
      }
      std::sort(queue.begin() + firstFound, queue.end());
      done++;
      // (some two hundred times at most)
      if (progress && (done - told) * std::uint64_t{200} >= n) {
        told = done;
        progress(static_cast<double>(done) / n);
      }
    }
  }

  // The groups, in the list's order.
  std::vector<unsigned int> groupOf(n, 0);
  for (unsigned int s = 0; s < n; s++) {
    const unsigned int first = joined.first(s);
    if (first == s) {
      groupOf[s] = static_cast<unsigned int>(out.groups.size());
      out.groups.emplace_back();
    }
    out.groups[groupOf[first]].push_back(s);
  }

  // Why each solution but a group's first is in its group: the links, from
  // the first outward, each told from the solution it brought in.
  std::vector<std::vector<unsigned int>> linked(n);
  for (const auto& [a, b] : links) {
    linked[a].push_back(b);
    linked[b].push_back(a);
  }
  std::fill(reached.begin(), reached.end(), 0);
  out.removed.reserve(links.size());
  for (const std::vector<unsigned int>& group : out.groups) {
    if (group.size() == 1) {
      continue;
    }
    queue.assign(1, group.front());
    reached[group.front()] = 1;
    for (std::size_t at = 0; at < queue.size(); at++) {
      if (stop.stopRequested()) {
        return stopped();
      }
      const unsigned int like = queue[at];
      std::vector<std::optional<Side>> likeSides;
      for (const unsigned int s : linked[like]) {
        if (reached[s] != 0) {
          continue;
        }
        reached[s] = 1;
        queue.push_back(s);
        if (likeSides.empty()) {
          likeSides = sidesOf(keyer, solutionAt(like), hashMask);
        }
        auto closest = closestTurn(own[s], likeSides, limit);
        if (!closest) {
          // only this one turned is like the other: that turn, and the
          // other's pieces
          closest = closestTurn(own[like], sidesOf(keyer, solutionAt(s), hashMask), limit);
        }
        SL_ASSERT(closest.has_value());
        const SolutionTurn& turn = turns[closest->first];
        out.removed.push_back(
            SwapLink{s, like, turn.transformation, mirrorSeen(turn), std::move(closest->second)});
      }
    }
  }
  std::sort(out.removed.begin(), out.removed.end(),
            [](const SwapLink& a, const SwapLink& b) { return a.solution < b.solution; });
  // the list's places
  for (std::vector<unsigned int>& group : out.groups) {
    for (unsigned int& s : group) {
      s = listed[s];
    }
  }
  for (SwapLink& link : out.removed) {
    link.solution = listed[link.solution];
    link.like = listed[link.like];
  }
  if (progress) {
    progress(1.0);
  }
  return out;
}

// ---- SwapSearch ----------------------------------------------------------------------

namespace {

// The problem alone with the puzzle's shapes and colors, on its grid:
// what findSwaps reads.
std::unique_ptr<Puzzle> problemCopy(const Puzzle& puzzle, const Problem& problem) {
  auto copy = std::make_unique<Puzzle>(puzzle.getGridType());
  copy->setTray(puzzle.tray());
  for (unsigned int c = 0; c < puzzle.colorNumber(); c++) {
    const Rgb rgb = puzzle.getColor(c);
    (void)copy->addColor(rgb.r, rgb.g, rgb.b);
  }
  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    (void)copy->addShape(puzzle.getShape(i).clone());
  }
  // with its solutions (addProblem copies the definition alone)
  (void)copy->appendProblem(problem);
  return copy;
}

}  // namespace

SwapSearch::SwapSearch(const Puzzle& puzzle, const Problem& problem, unsigned int limit,
                       std::vector<unsigned int> order)
    : puzzle_(problemCopy(puzzle, problem)),
      limit_(limit),
      order_(std::move(order)),
      end_(fail(Errc::InvalidState, "the comparison of the solutions has not ended")) {
  start();
}

SwapSearch::~SwapSearch() { finish(); }

void SwapSearch::run() {
  Result<SwapGroups> end =
      findSwapsInOrder(*puzzle_, puzzle_->getProblem(0), limit_, order_, stop_.token(),
                       [this](double done) { progress_.store(done, std::memory_order_relaxed); });
  const std::lock_guard<std::mutex> lock(mutex_);
  end_ = std::move(end);
}

Result<SwapGroups> SwapSearch::take() {
  SL_ASSERT_MSG(!active(), "a comparison's groups are taken once it has ended");
  const std::lock_guard<std::mutex> lock(mutex_);
  if (failure_) {
    return fail(Errc::Internal, *failure_);
  }
  return std::move(end_);
}

}  // namespace sl::app
