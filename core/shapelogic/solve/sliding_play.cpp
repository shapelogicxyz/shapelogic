// SPDX-License-Identifier: GPL-3.0-or-later
// Playing a sliding puzzle by hand (sliding_play.h, decision 0039): the
// slide search's own pieces, free cells, reach, routes and goal check
// (slide_board.h), asked of one position at a time. Moved here from
// sliding_search.cpp (cleanup item 21.1).
#include "shapelogic/solve/sliding_play.h"

#include "shapelogic/solve/slide_board.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sl::sliding {

using namespace detail;

// Playing by hand (sliding_play.h): the search's own pieces, free cells,
// reach, routes and goal check, asked of one position at a time.

namespace {

// What the play queries work on: the problem's pieces as drawn, at the
// places a layout gives. Filled in place and never moved: a GoalCheck looks
// at the pieces through `pieces`.
struct PlayBoard {
  PlayBoard() = default;
  PlayBoard(const PlayBoard&) = delete;
  PlayBoard& operator=(const PlayBoard&) = delete;

  const Voxel* tray = nullptr;
  std::vector<const Voxel*> pieces;
  std::vector<Cell3List> cells;
  // with nested slides only
  std::vector<Cell3List> outlines;
  SlideState state;
  bool hasGoal = false;

  // Empty, or why `places` is no position of the problem.
  std::string place(const Puzzle& puzzle, const Problem& problem,
                    std::span<const TrayCell> places, bool nested) {
    if (std::string why = layoutRefusal(puzzle, problem, false, places); !why.empty()) {
      return why;
    }
    tray = &problem.resultShape(puzzle);
    hasGoal = problem.slideMarks().any(true);
    const std::vector<LayoutPiece> list = layoutPieces(problem);
    for (std::size_t i = 0; i < list.size(); i++) {
      const Voxel& v = problem.partShape(puzzle, list[i].part);
      pieces.push_back(&v);
      cells.push_back(cellsOf(v));
      outlines.push_back(nested ? outlineOf(v) : Cell3List());
      // the hotspot's cell: the lowest corner less the lowest cell's offset
      Cell3 low = cells.back().front();
      for (const Cell3& c : cells.back()) {
        low = {std::min(low.x, c.x), std::min(low.y, c.y), std::min(low.z, c.z)};
      }
      state.places.push_back(
          Place{places[i][0] - low.x, places[i][1] - low.y, 0, places[i][2] - low.z});
    }
    return std::string();
  }
};

// The position is the goal: never without goals, which every position
// would meet.
bool playSolved(const PlayBoard& b, const GoalCheck& goals, const SlideState& s) {
  return b.hasGoal && goals.all(s);
}

// The groups piece `pi` may move as, as the search has them (legacySearch):
// alone; with nested slides also with what is nested in it; with partial
// nesting also the wider group.
std::vector<std::vector<unsigned int>> playMovers(const PlayBoard& b, const SlideState& s,
                                                  unsigned int pi, const PlayRules& rules) {
  std::vector<std::vector<unsigned int>> sets{{pi}};
  if (rules.nested || rules.partialNested) {
    std::vector<unsigned int> group = nestedGroup(b.cells, b.outlines, s, pi, false);
    const std::size_t whole = group.size();
    if (whole > 1) {
      sets.push_back(std::move(group));
    }
    if (rules.partialNested) {
      std::vector<unsigned int> wider = nestedGroup(b.cells, b.outlines, s, pi, true);
      if (wider.size() > whole) {
        sets.push_back(std::move(wider));
      }
    }
  }
  return sets;
}

// The position with the movers shifted.
SlideState shifted(const SlideState& s, const std::vector<unsigned int>& movers,
                   const SlideShift& by) {
  SlideState next = s;
  for (const unsigned int m : movers) {
    next.places[m].x += by[0];
    next.places[m].y += by[1];
    next.places[m].z += by[2];
  }
  return next;
}

// Whether the pieces (sorted) are a group that moves as one: a group of one
// of them.
bool movesAsOne(const PlayBoard& b, const SlideState& s, const std::vector<unsigned int>& sorted,
                const PlayRules& rules) {
  for (const unsigned int outer : sorted) {
    for (std::vector<unsigned int> set : playMovers(b, s, outer, rules)) {
      std::ranges::sort(set);
      if (set == sorted) {
        return true;
      }
    }
  }
  return false;
}

// A push (playPush): the pieces in the dragged group's way moved ahead of
// it in one direction, one move per unit. SLIDE-PUSH-PLAN.md's "Why it is
// right" has the argument: the distances are the least that any order of
// straight moves, each piece in at most one, can give (pieces that wait for
// each other moving together), and a search over the orders that give them
// finds one of the fewest moves. The tests check both.
class Pusher {
 public:
  Pusher(const PlayBoard& b, const PlayRules& rules, std::vector<unsigned int> drag, int dx,
         int dy)
      : b_(b), rules_(rules), drag_(std::move(drag)), dx_(dx), dy_(dy) {
    sx_ = static_cast<int>(b.tray->getX());
    sy_ = static_cast<int>(b.tray->getY());
    sz_ = static_cast<int>(b.tray->getZ());
    dragSorted_ = drag_;
    std::ranges::sort(dragSorted_);
    for (unsigned int p = 0; p < b.pieces.size(); p++) {
      // the groups each piece moves as where the push starts: the groups a
      // cycle no order can push may become
      startSets_.push_back(playMovers(b, b.state, p, rules));
      // the holes of its outline: the cells where it holds another piece
      Cell3List holes;
      for (const Cell3& c : b.outlines[p]) {
        if (std::ranges::none_of(b.cells[p], [&c](const Cell3& own) {
              return own.x == c.x && own.y == c.y && own.z == c.z;
            })) {
          holes.push_back(c);
        }
      }
      holes_.push_back(std::move(holes));
    }
  }

  // How far the dragged group can go in a straight line before anything
  // is in its way.
  [[nodiscard]] int freeRun() const {
    const std::vector<int> occ = occupancy(b_.state);
    int k = 0;
    while (wayFree(occ, b_.state, drag_, k + 1)) {
      k++;
    }
    return k;
  }

  // The moves of a push of length s, in order; empty with `why` set when
  // it cannot be pushed.
  [[nodiscard]] std::vector<PlayMove> push(int s, std::string& why) const {
    const std::size_t n = b_.pieces.size();
    std::vector<std::vector<unsigned int>> units{drag_};
    for (unsigned int p = 0; p < n; p++) {
      if (std::ranges::find(drag_, p) == drag_.end()) {
        units.push_back({p});
      }
    }
    // whether every unit joined so far lies in a group the search moves as
    // where the push starts: pieces that could go as one move
    bool groups = true;
    // each pass but the last joins units, so there are at most n of them
    for (std::size_t pass = 0; pass <= n; pass++) {
      sortUnits(units);
      std::vector<int> amount;
      if (!amounts(units, s, amount)) {
        // the distance rule meets a wall, or pieces that go as one would;
        // pieces that cannot go as one are interlocked
        if (!groups) {
          break;
        }
        why = "A piece would be pushed into a wall.";
        return {};
      }
      if (joinCycles(units, amount, groups)) {
        continue;
      }
      if (std::optional<std::vector<PlayMove>> moves = fewestOrder(units, amount)) {
        return std::move(*moves);
      }
      if (!joinGroup(units)) {
        break;
      }
    }
    why = "The pieces are interlocked: they cannot be pushed one move each.";
    return {};
  }

 private:
  // No order: more moves than any push has.
  static constexpr int kNone = 1 << 20;
  // The search gave up: more states than kMostStates.
  static constexpr int kGaveUp = kNone + 1;
  // The most states the search over the orders of one part looks at
  // before it takes the first move it finds at each one.
  static constexpr std::size_t kMostStates = 500;

  // The search over orders for one set of units and distances.
  struct Orders {
    const std::vector<std::vector<unsigned int>>& units;
    const std::vector<int>& amount;
    // the unit of each piece
    std::vector<std::size_t> unitOf;
    // each unit that is one piece whose moves change no group (inert)
    std::vector<bool> free;
    // the units of the part searched
    std::vector<bool> active;
    // for each set of units moved (after the free ones went): the fewest
    // moves left and the move that starts them; kNone when no order is left
    std::map<std::vector<bool>, std::pair<int, std::vector<unsigned int>>> best;
  };

  // The cell of the board at (x, y, z), or -1 off it.
  [[nodiscard]] int cellIndex(int x, int y, int z) const {
    if (x < 0 || y < 0 || z < 0 || x >= sx_ || y >= sy_ || z >= sz_) {
      return -1;
    }
    return x + (sx_ * (y + (sy_ * z)));
  }

  // The piece on each cell of the board, -1 none.
  [[nodiscard]] std::vector<int> occupancy(const SlideState& s) const {
    std::vector<int> occ(idx(sx_ * sy_ * sz_), -1);
    for (std::size_t p = 0; p < b_.cells.size(); p++) {
      const Place& pl = s.places[p];
      for (const Cell3& c : b_.cells[p]) {
        const int i = cellIndex(pl.x + c.x, pl.y + c.y, pl.z + c.z);
        if (i >= 0) {
          occ[idx(i)] = static_cast<int>(p);
        }
      }
    }
    return occ;
  }

  // Whether the unit can go `a` cells straight on, through floor no other
  // piece fills.
  [[nodiscard]] bool wayFree(const std::vector<int>& occ, const SlideState& s,
                             const std::vector<unsigned int>& unit, int a) const {
    for (int k = 1; k <= a; k++) {
      for (const unsigned int m : unit) {
        const Place& pl = s.places[m];
        for (const Cell3& c : b_.cells[m]) {
          const int x = pl.x + c.x + (k * dx_);
          const int y = pl.y + c.y + (k * dy_);
          const int z = pl.z + c.z;
          if (!isFloor(*b_.tray, x, y, z)) {
            return false;
          }
          const int w = occ[idx(cellIndex(x, y, z))];
          if (w >= 0 && std::ranges::find(unit, static_cast<unsigned int>(w)) == unit.end()) {
            return false;
          }
        }
      }
    }
    return true;
  }

  // Ties are broken by the pieces' order: units by their lowest piece.
  static void sortUnits(std::vector<std::vector<unsigned int>>& units) {
    std::ranges::stable_sort(units, {}, [](const std::vector<unsigned int>& u) {
      return *std::ranges::min_element(u);
    });
  }

  [[nodiscard]] std::vector<std::size_t> unitsOf(
      const std::vector<std::vector<unsigned int>>& units) const {
    std::vector<std::size_t> unitOf(b_.pieces.size());
    for (std::size_t u = 0; u < units.size(); u++) {
      for (const unsigned int m : units[u]) {
        unitOf[m] = u;
      }
    }
    return unitOf;
  }

  // The distance rule: the dragged unit moves s, every other unit as far
  // as the units whose way reaches it push it (their distance less the gap
  // between), repeated until nothing changes. False when a unit's way meets
  // a wall.
  [[nodiscard]] bool amounts(const std::vector<std::vector<unsigned int>>& units, int s,
                             std::vector<int>& amount) const {
    const std::vector<int> occ = occupancy(b_.state);
    const std::vector<std::size_t> unitOf = unitsOf(units);
    amount.assign(units.size(), 0);
    amount[unitOf[drag_.front()]] = s;
    // each distance only grows and none passes s, so this ends
    for (bool changed = true; changed;) {
      changed = false;
      for (std::size_t u = 0; u < units.size(); u++) {
        for (int k = 1; k <= amount[u]; k++) {
          for (const unsigned int m : units[u]) {
            const Place& pl = b_.state.places[m];
            for (const Cell3& c : b_.cells[m]) {
              const int x = pl.x + c.x + (k * dx_);
              const int y = pl.y + c.y + (k * dy_);
              const int z = pl.z + c.z;
              if (!isFloor(*b_.tray, x, y, z)) {
                return false;
              }
              const int w = occ[idx(cellIndex(x, y, z))];
              if (w < 0 || unitOf[idx(w)] == u) {
                continue;
              }
              // the gap is k - 1 cells
              const int need = amount[u] - k + 1;
              if (need > amount[unitOf[idx(w)]]) {
                amount[unitOf[idx(w)]] = need;
                changed = true;
              }
            }
          }
        }
      }
    }
    return true;
  }

  // waits[u][v]: unit v fills a cell of u's way where the push starts, each
  // unit going its distance, so v moves before u or with it.
  [[nodiscard]] std::vector<std::vector<bool>> waitsOf(
      const std::vector<std::vector<unsigned int>>& units, const std::vector<int>& amount) const {
    const std::size_t k = units.size();
    const std::vector<std::size_t> unitOf = unitsOf(units);
    const std::vector<int> occ = occupancy(b_.state);
    std::vector<std::vector<bool>> waits(k, std::vector<bool>(k, false));
    for (std::size_t u = 0; u < k; u++) {
      for (int step = 1; step <= amount[u]; step++) {
        for (const unsigned int m : units[u]) {
          const Place& pl = b_.state.places[m];
          for (const Cell3& c : b_.cells[m]) {
            const int cell =
                cellIndex(pl.x + c.x + (step * dx_), pl.y + c.y + (step * dy_), pl.z + c.z);
            const int w = cell < 0 ? -1 : occ[idx(cell)];
            if (w >= 0 && unitOf[idx(w)] != u) {
              waits[u][unitOf[idx(w)]] = true;
            }
          }
        }
      }
    }
    return waits;
  }

  // Units that wait for each other, a cycle of "fills a cell of the other's
  // way" with each unit going its distance, can only go in one move, so by
  // one distance: each strongly connected set of two or more becomes one
  // unit. True when any did (the distances are then found again); `groups`
  // made false when one lies in no group the search moves as where the push
  // starts.
  [[nodiscard]] bool joinCycles(std::vector<std::vector<unsigned int>>& units,
                                const std::vector<int>& amount, bool& groups) const {
    const std::size_t k = units.size();
    std::vector<std::vector<bool>> waits = waitsOf(units, amount);
    // the closure: who waits, directly or not, for whom
    for (std::size_t m = 0; m < k; m++) {
      for (std::size_t i = 0; i < k; i++) {
        for (std::size_t j = 0; j < k && waits[i][m]; j++) {
          if (waits[m][j]) {
            waits[i][j] = true;
          }
        }
      }
    }
    std::vector<std::vector<unsigned int>> joined;
    std::vector<bool> placed(k, false);
    bool any = false;
    for (std::size_t i = 0; i < k; i++) {
      if (placed[i]) {
        continue;
      }
      std::vector<unsigned int> unit;
      for (std::size_t j = i; j < k; j++) {
        if (j == i || (waits[i][j] && waits[j][i])) {
          placed[j] = true;
          unit.insert(unit.end(), units[j].begin(), units[j].end());
        }
      }
      if (unit.size() > units[i].size()) {
        any = true;
        groups = groups && inStartGroup(unit);
      }
      joined.push_back(std::move(unit));
    }
    if (any) {
      units = std::move(joined);
    }
    return any;
  }

  // Whether the pieces lie in one group the search moves as where the push
  // starts.
  [[nodiscard]] bool inStartGroup(const std::vector<unsigned int>& pieces) const {
    std::vector<unsigned int> sorted = pieces;
    std::ranges::sort(sorted);
    return std::ranges::any_of(startSets_, [&sorted](const auto& sets) {
      return std::ranges::any_of(sets, [&sorted](std::vector<unsigned int> set) {
        std::ranges::sort(set);
        return std::ranges::includes(set, sorted);
      });
    });
  }

  // When no order gives the distances: the first unit of several pieces,
  // other than the dragged group, that a larger group the search moves as
  // where the push starts holds, with whole units besides, becomes the
  // smallest such group, whose pieces then move by one distance. False when
  // there is none.
  [[nodiscard]] bool joinGroup(std::vector<std::vector<unsigned int>>& units) const {
    const std::vector<std::size_t> unitOf = unitsOf(units);
    for (const std::vector<unsigned int>& unit : units) {
      std::vector<unsigned int> sorted = unit;
      std::ranges::sort(sorted);
      if (unit.size() < 2 || sorted == dragSorted_) {
        continue;
      }
      const std::vector<unsigned int>* best = nullptr;
      for (const unsigned int p : unit) {
        for (const std::vector<unsigned int>& set : startSets_[p]) {
          std::vector<unsigned int> group = set;
          std::ranges::sort(group);
          const bool whole = std::ranges::all_of(set, [&](unsigned int m) {
            return std::ranges::all_of(units[unitOf[m]], [&group](unsigned int q) {
              return std::ranges::binary_search(group, q);
            });
          });
          if (set.size() > unit.size() && std::ranges::includes(group, sorted) && whole &&
              (best == nullptr || set.size() < best->size())) {
            best = &set;
          }
        }
      }
      if (best == nullptr) {
        continue;
      }
      std::vector<std::vector<unsigned int>> kept;
      for (const std::vector<unsigned int>& other : units) {
        if (std::ranges::find(*best, other.front()) == best->end()) {
          kept.push_back(other);
        }
      }
      kept.push_back(*best);
      units = std::move(kept);
      return true;
    }
    return false;
  }

  // The pieces (q, p) with p in a hole of q's outline at places they can
  // hold at one time, each before or after its move (`after[u][v]`: unit u
  // moves after unit v, so u's place after its move never meets v's
  // before): where a move of one can change the groups the other moves in.
  // A piece in no such pair is inert: its moves change no group the search
  // moves as.
  [[nodiscard]] std::vector<std::pair<unsigned int, unsigned int>> holdings(
      const std::vector<std::vector<unsigned int>>& units, const std::vector<int>& amount,
      const std::vector<std::vector<bool>>& after) const {
    const std::size_t n = b_.pieces.size();
    const std::vector<std::size_t> unitOf = unitsOf(units);
    // the cells of a piece at its place before (false) or after its move,
    // from its cells or its holes
    const auto cellsAt = [&](unsigned int p, bool moved, const Cell3List& of) {
      const int a = moved ? amount[unitOf[p]] : 0;
      const Place& pl = b_.state.places[p];
      std::vector<int> out;
      for (const Cell3& c : of) {
        const int i = cellIndex(pl.x + c.x + (a * dx_), pl.y + c.y + (a * dy_), pl.z + c.z);
        if (i >= 0) {
          out.push_back(i);
        }
      }
      return out;
    };
    // whether q's place (moved or not) and p's can be held at one time
    const auto together = [&](unsigned int q, bool qMoved, unsigned int p, bool pMoved) {
      const std::size_t uq = unitOf[q];
      const std::size_t up = unitOf[p];
      if (qMoved == pMoved) {
        return true;
      }
      return uq != up && (pMoved ? !after[up][uq] : !after[uq][up]);
    };
    std::vector<std::pair<unsigned int, unsigned int>> pairs;
    for (unsigned int q = 0; q < n; q++) {
      for (unsigned int p = 0; p < n && !holes_[q].empty(); p++) {
        bool holds = false;
        for (const bool qMoved : {false, true}) {
          for (const bool pMoved : {false, true}) {
            if (holds || p == q || (qMoved && amount[unitOf[q]] == 0) ||
                (pMoved && amount[unitOf[p]] == 0) || !together(q, qMoved, p, pMoved)) {
              continue;
            }
            const std::vector<int> hole = cellsAt(q, qMoved, holes_[q]);
            holds = std::ranges::any_of(cellsAt(p, pMoved, b_.cells[p]), [&hole](int i) {
              return std::ranges::find(hole, i) != hole.end();
            });
          }
        }
        if (holds) {
          pairs.emplace_back(q, p);
        }
      }
    }
    return pairs;
  }

  // The move of a group by `a`: the dragged group's pieces as given.
  [[nodiscard]] PlayMove moveOf(const std::vector<unsigned int>& movers, int a) const {
    std::vector<unsigned int> sorted = movers;
    std::ranges::sort(sorted);
    return {sorted == dragSorted_ ? drag_ : movers, SlideShift{a * dx_, a * dy_, 0}};
  }

  // The position with the units moved.
  [[nodiscard]] SlideState placed(const Orders& o, const std::vector<bool>& moved) const {
    SlideState at = b_.state;
    for (std::size_t u = 0; u < moved.size(); u++) {
      if (moved[u]) {
        at = shifted(at, o.units[u], SlideShift{o.amount[u] * dx_, o.amount[u] * dy_, 0});
      }
    }
    return at;
  }

  // Whether every unit of the part that moves has moved.
  [[nodiscard]] static bool done(const Orders& o, const std::vector<bool>& moved) {
    for (std::size_t u = 0; u < moved.size(); u++) {
      if (o.active[u] && !moved[u] && o.amount[u] > 0) {
        return false;
      }
    }
    return true;
  }

  // The free units go as soon as their way is free, the first in the
  // pieces' order each time: moving a unit forward never puts a cell in the
  // way of a unit still to move, and a free unit changes no group, so some
  // order of the fewest moves makes its move at once.
  void freeGo(const Orders& o, std::vector<bool>& moved, SlideState& at,
              std::vector<PlayMove>* out) const {
    for (bool progress = true; progress;) {
      progress = false;
      const std::vector<int> occ = occupancy(at);
      for (std::size_t u = 0; u < moved.size(); u++) {
        if (o.active[u] && !moved[u] && o.amount[u] > 0 && o.free[u] &&
            wayFree(occ, at, o.units[u], o.amount[u])) {
          at = shifted(at, o.units[u], SlideShift{o.amount[u] * dx_, o.amount[u] * dy_, 0});
          moved[u] = true;
          if (out != nullptr) {
            out->push_back(moveOf(o.units[u], o.amount[u]));
          }
          progress = true;
          break;
        }
      }
    }
  }

  // The moves that can be made at `at`: each group the search moves as
  // there that is whole units of the part still to move, all of one
  // distance, whose straight way is free. Groups of several pieces first,
  // then the pieces' order.
  [[nodiscard]] std::vector<std::vector<unsigned int>> movesAt(const Orders& o,
                                                               const std::vector<bool>& moved,
                                                               const SlideState& at) const {
    const std::vector<int> occ = occupancy(at);
    std::vector<std::vector<unsigned int>> groups;
    std::vector<std::vector<unsigned int>> singles;
    std::vector<std::vector<unsigned int>> seen;
    for (unsigned int p = 0; p < b_.pieces.size(); p++) {
      const std::size_t u = o.unitOf[p];
      if (!o.active[u] || moved[u] || o.amount[u] == 0) {
        continue;
      }
      for (std::vector<unsigned int>& set : playMovers(b_, at, p, rules_)) {
        std::vector<std::size_t> touched;
        std::size_t covered = 0;
        bool ok = true;
        for (const unsigned int m : set) {
          const std::size_t v = o.unitOf[m];
          if (!o.active[v] || moved[v] || o.amount[v] != o.amount[u]) {
            ok = false;
            break;
          }
          if (std::ranges::find(touched, v) == touched.end()) {
            touched.push_back(v);
            covered += o.units[v].size();
          }
        }
        // a unit only partly in the group would be split
        if (!ok || covered != set.size()) {
          continue;
        }
        std::vector<unsigned int> sorted = set;
        std::ranges::sort(sorted);
        if (std::ranges::find(seen, sorted) != seen.end()) {
          continue;
        }
        seen.push_back(std::move(sorted));
        if (wayFree(occ, at, set, o.amount[u])) {
          (set.size() > 1 ? groups : singles).push_back(std::move(set));
        }
      }
    }
    groups.insert(groups.end(), std::make_move_iterator(singles.begin()),
                  std::make_move_iterator(singles.end()));
    return groups;
  }

  // The fewest moves that finish the part from the units `moved`; kNone
  // when no order does, kGaveUp past kMostStates.
  [[nodiscard]] int fewest(Orders& o, std::vector<bool> moved) const {
    SlideState at = placed(o, moved);
    const auto before = std::ranges::count(moved, true);
    freeGo(o, moved, at, nullptr);
    const auto went = static_cast<int>(std::ranges::count(moved, true) - before);
    if (done(o, moved)) {
      return went;
    }
    if (const auto it = o.best.find(moved); it != o.best.end()) {
      return it->second.first >= kNone ? kNone : went + it->second.first;
    }
    if (o.best.size() >= kMostStates) {
      return kGaveUp;
    }
    int least = kNone;
    std::vector<unsigned int> first;
    for (std::vector<unsigned int>& set : movesAt(o, moved, at)) {
      std::vector<bool> next = moved;
      for (const unsigned int m : set) {
        next[o.unitOf[m]] = true;
      }
      const int rest = fewest(o, std::move(next));
      if (rest == kGaveUp) {
        return kGaveUp;
      }
      if (rest < kNone && rest + 1 < least) {
        least = rest + 1;
        first = std::move(set);
        // no order finishes in fewer than one move
        if (least == 1) {
          break;
        }
      }
    }
    o.best.emplace(std::move(moved), std::make_pair(least, std::move(first)));
    return least >= kNone ? kNone : went + least;
  }

  // The moves of one part from the units `moved`, an order of the fewest
  // (past kMostStates, the first move found at each state); none when no
  // order makes them.
  [[nodiscard]] std::optional<std::vector<PlayMove>> partOrder(Orders& o,
                                                             std::vector<bool> moved) const {
    o.best.clear();
    const int least = fewest(o, moved);
    if (least >= kNone && least != kGaveUp) {
      return std::nullopt;
    }
    std::vector<PlayMove> moves;
    SlideState at = placed(o, moved);
    for (;;) {
      freeGo(o, moved, at, &moves);
      if (done(o, moved)) {
        return moves;
      }
      std::vector<unsigned int> set;
      if (least == kGaveUp) {
        std::vector<std::vector<unsigned int>> can = movesAt(o, moved, at);
        if (can.empty()) {
          return std::nullopt;
        }
        set = std::move(can.front());
      } else {
        set = o.best.at(moved).second;
      }
      const int a = o.amount[o.unitOf[set.front()]];
      moves.push_back(moveOf(set, a));
      at = shifted(at, set, SlideShift{a * dx_, a * dy_, 0});
      for (const unsigned int m : set) {
        moved[o.unitOf[m]] = true;
      }
    }
  }

  // An order of the fewest moves that moves each unit by its distance, a
  // group the search moves as at each move; none when there is no such
  // order. The units fall into parts that cannot change each other's moves:
  // no unit of one in the way of another's, no piece of one in a hole of
  // another's (pieces that stay joining the parts they touch), but for the
  // dragged unit, which every unit pushed goes before. Each part is searched
  // alone, the dragged unit's last with the others moved; their moves are
  // then made in turn, of the parts' next moves whose way is free a group of
  // several pieces first, then the pieces' order.
  [[nodiscard]] std::optional<std::vector<PlayMove>> fewestOrder(
      const std::vector<std::vector<unsigned int>>& units, const std::vector<int>& amount) const {
    const std::size_t n = b_.pieces.size();
    const std::size_t k = units.size();
    Orders o{units, amount, unitsOf(units), {}, {}, {}};
    // the parts: pieces joined by a unit, a wait or a hole
    std::vector<unsigned int> root(n);
    for (unsigned int p = 0; p < n; p++) {
      root[p] = p;
    }
    const auto find = [&root](unsigned int p) {
      while (root[p] != p) {
        p = root[p] = root[root[p]];
      }
      return p;
    };
    const auto join = [&](unsigned int p, unsigned int q) { root[find(p)] = find(q); };
    const std::size_t dragUnit = o.unitOf[drag_.front()];
    const std::vector<std::vector<bool>> waits = waitsOf(units, amount);
    for (std::size_t u = 0; u < k; u++) {
      for (const unsigned int m : units[u]) {
        join(m, units[u].front());
      }
      for (std::size_t v = 0; v < k && u != dragUnit; v++) {
        if (waits[u][v]) {
          join(units[u].front(), units[v].front());
        }
      }
    }
    // who moves after whom: the waits, directly or not
    std::vector<std::vector<bool>> after = waits;
    for (std::size_t m = 0; m < k; m++) {
      for (std::size_t i = 0; i < k; i++) {
        for (std::size_t j = 0; j < k && after[i][m]; j++) {
          if (after[m][j]) {
            after[i][j] = true;
          }
        }
      }
    }
    std::vector<bool> inert(n, true);
    for (const auto& [q, p] : holdings(units, amount, after)) {
      join(q, p);
      inert[q] = false;
      inert[p] = false;
    }
    for (const std::vector<unsigned int>& unit : units) {
      o.free.push_back(unit.size() == 1 && inert[unit.front()]);
    }
    // each part's units that move, the parts in the order of their first
    // unit, the dragged unit's last
    std::vector<std::vector<std::size_t>> parts;
    std::vector<unsigned int> partRoot;
    for (std::size_t u = 0; u < k; u++) {
      if (amount[u] == 0) {
        continue;
      }
      const unsigned int r = find(units[u].front());
      const auto at = std::ranges::find(partRoot, r);
      if (at == partRoot.end()) {
        partRoot.push_back(r);
        parts.push_back({u});
      } else {
        parts[static_cast<std::size_t>(at - partRoot.begin())].push_back(u);
      }
    }
    const unsigned int dragRoot = find(drag_.front());
    std::ranges::stable_partition(parts, [&](const std::vector<std::size_t>& part) {
      return find(units[part.front()].front()) != dragRoot;
    });
    std::vector<std::vector<PlayMove>> orders;
    for (const std::vector<std::size_t>& part : parts) {
      o.active.assign(k, false);
      for (const std::size_t u : part) {
        o.active[u] = true;
      }
      std::vector<bool> moved(k, false);
      if (&part == &parts.back()) {
        for (std::size_t u = 0; u < k; u++) {
          moved[u] = !o.active[u] && amount[u] > 0;
        }
      }
      std::optional<std::vector<PlayMove>> moves = partOrder(o, std::move(moved));
      if (!moves) {
        return std::nullopt;
      }
      orders.push_back(std::move(*moves));
    }
    // the parts' moves in turn
    std::vector<PlayMove> moves;
    std::vector<std::size_t> next(orders.size(), 0);
    SlideState at = b_.state;
    for (bool more = true; more;) {
      more = false;
      const std::vector<int> occ = occupancy(at);
      std::optional<std::size_t> pick;
      const auto key = [&orders, &next](std::size_t i) {
        const PlayMove& m = orders[i][next[i]];
        return std::make_pair(m.movers.size() > 1 ? 0 : 1, *std::ranges::min_element(m.movers));
      };
      for (std::size_t i = 0; i < orders.size(); i++) {
        if (next[i] == orders[i].size()) {
          continue;
        }
        more = true;
        const PlayMove& m = orders[i][next[i]];
        if (wayFree(occ, at, m.movers, std::abs(m.by[0]) + std::abs(m.by[1])) &&
            (!pick || key(i) < key(*pick))) {
          pick = i;
        }
      }
      if (!more) {
        break;
      }
      SL_ASSERT_MSG(pick.has_value(), "a part's next move is never kept waiting by the others");
      const PlayMove& m = orders[*pick][next[*pick]++];
      at = shifted(at, m.movers, m.by);
      moves.push_back(m);
    }
    return moves;
  }

  const PlayBoard& b_;
  const PlayRules& rules_;
  std::vector<unsigned int> drag_;
  std::vector<unsigned int> dragSorted_;
  int dx_;
  int dy_;
  int sx_ = 0;
  int sy_ = 0;
  int sz_ = 0;
  std::vector<std::vector<std::vector<unsigned int>>> startSets_;
  std::vector<Cell3List> holes_;
};

}  // namespace

PlayStart playStart(const Puzzle& puzzle, const Problem& problem) {
  PlayStart out;
  const std::optional<std::vector<TrayCell>> at = startLayout(puzzle, problem, &out.error);
  if (!at) {
    return out;
  }
  PlayBoard b;
  if (std::string why = b.place(puzzle, problem, *at, false); !why.empty()) {
    out.error = std::move(why);
    return out;
  }
  const std::vector<LayoutPiece> list = layoutPieces(problem);
  for (std::size_t i = 0; i < list.size(); i++) {
    // the lowest corner in the shape's own grid: its cells are from the hotspot
    const Voxel& v = *b.pieces[i];
    Cell3 low = b.cells[i].front();
    for (const Cell3& c : b.cells[i]) {
      low = {std::min(low.x, c.x), std::min(low.y, c.y), std::min(low.z, c.z)};
    }
    out.pieces.push_back({list[i].shapeId,
                          (*at)[i],
                          layoutCells(v, TrayCell{0, 0, 0}),
                          TrayCell{low.x + v.getHx(), low.y + v.getHy(), low.z + v.getHz()}});
  }
  const GoalCheck goals(puzzle, problem, b.pieces);
  out.hasGoal = b.hasGoal;
  out.solved = playSolved(b, goals, b.state);
  return out;
}

Result<std::vector<PlayGroup>> playReach(const Puzzle& puzzle, const Problem& problem,
                                         std::span<const TrayCell> places, unsigned int piece,
                                         const PlayRules& rules) {
  PlayBoard b;
  if (std::string why = b.place(puzzle, problem, places, rules.nested || rules.partialNested);
      !why.empty()) {
    return fail(Errc::InvalidArgument, std::move(why));
  }
  if (piece >= b.pieces.size()) {
    return fail(Errc::InvalidArgument, "The problem has no piece " + std::to_string(piece) + ".");
  }
  const GoalCheck goals(puzzle, problem, b.pieces);
  std::vector<std::vector<unsigned int>> sets = playMovers(b, b.state, piece, rules);
  // a piece nested in another may also move it: pushed into the walls it
  // sits in, it takes them along. The move is the outer piece's (its group,
  // the outer piece first); the innermost of them first, each set once
  if (rules.nested || rules.partialNested) {
    std::vector<std::vector<unsigned int>> seen;
    for (std::vector<unsigned int> set : sets) {
      std::ranges::sort(set);
      seen.push_back(std::move(set));
    }
    std::vector<std::vector<unsigned int>> outer;
    for (unsigned int q = 0; q < b.pieces.size(); q++) {
      if (q == piece) {
        continue;
      }
      for (std::vector<unsigned int>& set : playMovers(b, b.state, q, rules)) {
        std::vector<unsigned int> sorted = set;
        std::ranges::sort(sorted);
        if (std::ranges::binary_search(sorted, piece) &&
            std::ranges::find(seen, sorted) == seen.end()) {
          seen.push_back(std::move(sorted));
          outer.push_back(std::move(set));
        }
      }
    }
    std::ranges::stable_sort(outer, {}, &std::vector<unsigned int>::size);
    for (std::vector<unsigned int>& set : outer) {
      sets.push_back(std::move(set));
    }
  }
  std::vector<PlayGroup> out;
  for (std::vector<unsigned int>& movers : sets) {
    PlayGroup g;
    for (const SlideShift& by :
         reachableShifts(*b.tray, b.cells, b.state, movers, rules.verticalMoves)) {
      g.stops.push_back({by, playSolved(b, goals, shifted(b.state, movers, by))});
    }
    g.movers = std::move(movers);
    out.push_back(std::move(g));
  }
  return out;
}

Result<PlayReplay> playReplay(const Puzzle& puzzle, const Problem& problem,
                              std::span<const TrayCell> places, std::span<const PlayMove> moves,
                              const PlayRules& rules) {
  PlayBoard b;
  if (std::string why = b.place(puzzle, problem, places, rules.nested || rules.partialNested);
      !why.empty()) {
    return fail(Errc::InvalidArgument, std::move(why));
  }
  const GoalCheck goals(puzzle, problem, b.pieces);
  PlayReplay out;
  SlideState s = b.state;
  out.solved = playSolved(b, goals, s);
  for (const PlayMove& m : moves) {
    std::vector<unsigned int> sorted = m.movers;
    std::ranges::sort(sorted);
    ShiftList route;
    if (sorted.empty() || sorted.back() >= b.pieces.size() ||
        std::ranges::adjacent_find(sorted) != sorted.end()) {
      out.error = "The move names pieces the problem does not have.";
    } else if (m.by == SlideShift{0, 0, 0}) {
      out.error = "The move goes nowhere.";
    } else if (!movesAsOne(b, s, sorted, rules)) {
      out.error = "Those pieces do not move as one.";
    } else {
      // in its layer when it can be, as a solution's route is drawn
      if (m.by[2] == 0) {
        route = fewestTurns(*b.tray, b.cells, s, sorted, m.by, false);
      }
      if (route.empty() && rules.verticalMoves) {
        route = fewestTurns(*b.tray, b.cells, s, sorted, m.by, true);
      }
      if (route.empty()) {
        out.error = sorted.size() == 1 ? "The piece cannot get there."
                                       : "The pieces cannot get there.";
      }
    }
    if (!out.error.empty()) {
      break;
    }
    s = shifted(s, sorted, m.by);
    out.steps.push_back({std::move(route), playSolved(b, goals, s)});
  }
  return out;
}

Result<PlayPush> playPush(const Puzzle& puzzle, const Problem& problem,
                          std::span<const TrayCell> places, std::span<const unsigned int> movers,
                          const SlideShift& direction, const PlayRules& rules) {
  PlayBoard b;
  if (std::string why = b.place(puzzle, problem, places, rules.nested || rules.partialNested);
      !why.empty()) {
    return fail(Errc::InvalidArgument, std::move(why));
  }
  std::vector<unsigned int> sorted(movers.begin(), movers.end());
  std::ranges::sort(sorted);
  if (sorted.empty() || sorted.back() >= b.pieces.size() ||
      std::ranges::adjacent_find(sorted) != sorted.end()) {
    return fail(Errc::InvalidArgument, "The push names pieces the problem does not have.");
  }
  if (!movesAsOne(b, b.state, sorted, rules)) {
    return fail(Errc::InvalidArgument, "Those pieces do not move as one.");
  }
  const int dx = direction[0];
  const int dy = direction[1];
  if (direction[2] != 0 || std::abs(dx) + std::abs(dy) != 1) {
    return fail(Errc::InvalidArgument, "A push goes one step in the layer: [1, 0, 0], [-1, 0, 0], [0, 1, 0] or [0, -1, 0].");
  }
  const GoalCheck goals(puzzle, problem, b.pieces);
  const Pusher pusher(b, rules, std::vector<unsigned int>(movers.begin(), movers.end()), dx, dy);
  PlayPush out;
  // every length ends in a wall at the latest, where the group leaves the board
  for (int s = pusher.freeRun() + 1;; s++) {
    std::vector<PlayMove> moves = pusher.push(s, out.refused);
    if (moves.empty()) {
      break;
    }
    // each step one move as playReplay has them: a group that moves as one,
    // to a shift it can reach; none twice; the dragged group moved by s
    PlayPushLength length;
    length.by = s;
    SlideState at = b.state;
    std::vector<std::vector<unsigned int>> seen;
    for (const PlayMove& m : moves) {
      std::vector<unsigned int> group = m.movers;
      std::ranges::sort(group);
      const ShiftList reach =
          reachableShifts(*b.tray, b.cells, at, m.movers, /*vertical=*/false);
      const bool legal = movesAsOne(b, at, group, rules) &&
                         std::ranges::find(reach, m.by) != reach.end() &&
                         std::ranges::find(seen, group) == seen.end();
      SL_ASSERT_MSG(legal, "a push's step is no move of the game");
      seen.push_back(std::move(group));
      at = shifted(at, m.movers, m.by);
      length.solved.push_back(playSolved(b, goals, at));
    }
    for (const unsigned int m : movers) {
      const Place& from = b.state.places[m];
      const Place& to = at.places[m];
      const bool there = to.x == from.x + (s * dx) && to.y == from.y + (s * dy) && to.z == from.z;
      SL_ASSERT_MSG(there, "a push leaves the dragged group short");
    }
    length.moves = std::move(moves);
    out.lengths.push_back(std::move(length));
  }
  return out;
}

}  // namespace sl::sliding
