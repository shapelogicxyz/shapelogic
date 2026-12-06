// SPDX-License-Identifier: GPL-3.0-or-later
// Playing a sliding puzzle by hand (sliding_play.h, decision 0039): the
// slide search's own pieces, free cells, reach, routes and goal check
// (slide_board.h), asked of one position at a time. Moved here from
// sliding_search.cpp (cleanup item 21.1).
#include "shapelogic/solve/sliding_play.h"

#include "shapelogic/solve/slide_board.h"

#include <algorithm>
#include <cstdlib>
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
// it in one direction, one move per unit. The argument that each push is
// legal moves of the game, and as few as the search needs, is
// SLIDE-PUSH-PLAN.md's "Why it is right"; the tests check both.
class Pusher {
 public:
  Pusher(const PlayBoard& b, const PlayRules& rules, std::vector<unsigned int> drag, int dx,
         int dy)
      : b_(b), rules_(rules), drag_(std::move(drag)), dx_(dx), dy_(dy) {
    sx_ = static_cast<int>(b.tray->getX());
    sy_ = static_cast<int>(b.tray->getY());
    sz_ = static_cast<int>(b.tray->getZ());
    // the groups each piece moves as where the push starts: the only
    // groups a cycle or a carried group may become
    for (unsigned int p = 0; p < b.pieces.size(); p++) {
      startSets_.push_back(playMovers(b, b.state, p, rules));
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
    // each contraction joins units, so there are at most n of them
    for (std::size_t attempt = 0; attempt <= n; attempt++) {
      sortUnits(units);
      std::vector<int> amount;
      if (!amounts(units, s, amount)) {
        why = "A piece would be pushed into a wall.";
        return {};
      }
      std::vector<std::size_t> pending;
      for (std::size_t u = 0; u < units.size(); u++) {
        if (amount[u] > 0) {
          pending.push_back(u);
        }
      }
      SlideState at = b_.state;
      std::vector<std::size_t> order = greedy(units, amount, pending, at);
      if (pending.empty()) {
        carry(units, amount, order);
        return movesOf(units, amount, order);
      }
      if (!contract(units, amount, pending, at)) {
        break;
      }
    }
    why = "The pieces are interlocked: they cannot be pushed one move each.";
    return {};
  }

 private:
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

  // The distance rule: the dragged unit moves s, every other unit as far
  // as the units whose way reaches it push it (their distance less the gap
  // between), repeated until nothing changes. False when a unit's way meets
  // a wall.
  [[nodiscard]] bool amounts(const std::vector<std::vector<unsigned int>>& units, int s,
                             std::vector<int>& amount) const {
    const std::vector<int> occ = occupancy(b_.state);
    std::vector<std::size_t> unitOf(b_.pieces.size());
    for (std::size_t u = 0; u < units.size(); u++) {
      for (const unsigned int m : units[u]) {
        unitOf[m] = u;
      }
    }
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

  // Whether the unit of several pieces is still a group that moves as one
  // at `s` (a piece alone always is).
  [[nodiscard]] bool stillOne(const SlideState& s, const std::vector<unsigned int>& unit) const {
    if (unit.size() == 1) {
      return true;
    }
    std::vector<unsigned int> sorted = unit;
    std::ranges::sort(sorted);
    return movesAsOne(b_, s, sorted, rules_);
  }

  [[nodiscard]] SlideState moved(const SlideState& s, const std::vector<unsigned int>& unit,
                                 int a) const {
    return shifted(s, unit, SlideShift{a * dx_, a * dy_, 0});
  }

  // The greedy order: again and again the first pending unit whose
  // straight way is free and that still moves as one is moved. Moving a
  // unit forward never puts a cell in another's way that was not there, so
  // what is left pending when this stops cannot be pushed one move each.
  // A unit of several pieces goes before a piece alone: a piece moved
  // first could come to lie in its outline, making it no group the search
  // moves (a piece alone always is one). `at` ends as the position reached.
  [[nodiscard]] std::vector<std::size_t> greedy(const std::vector<std::vector<unsigned int>>& units,
                                                const std::vector<int>& amount,
                                                std::vector<std::size_t>& pending,
                                                SlideState& at) const {
    std::vector<std::size_t> order;
    for (bool progress = true; progress && !pending.empty();) {
      progress = false;
      const std::vector<int> occ = occupancy(at);
      for (const bool groups : {true, false}) {
        for (auto it = pending.begin(); it != pending.end(); ++it) {
          const std::size_t u = *it;
          if ((units[u].size() > 1) == groups && wayFree(occ, at, units[u], amount[u]) &&
              stillOne(at, units[u])) {
            at = moved(at, units[u], amount[u]);
            order.push_back(u);
            pending.erase(it);
            progress = true;
            break;
          }
        }
        if (progress) {
          break;
        }
      }
    }
    return order;
  }

  // The units left pending that wait for each other: a cycle of the "is in
  // the way of" relation among them (a strongly connected set of two or
  // more) becomes the smallest group, where the push starts, that moves as
  // one, holds the whole cycle and carries from one of its pieces. False
  // when no cycle lies in such a group, or the group would split a unit.
  [[nodiscard]] bool contract(std::vector<std::vector<unsigned int>>& units,
                              const std::vector<int>& amount,
                              const std::vector<std::size_t>& pending,
                              const SlideState& at) const {
    const std::size_t k = pending.size();
    const std::vector<int> occ = occupancy(at);
    // reach[i][j]: unit pending[j] fills a cell of pending[i]'s way
    std::vector<std::vector<bool>> reach(k, std::vector<bool>(k, false));
    for (std::size_t i = 0; i < k; i++) {
      const std::vector<unsigned int>& unit = units[pending[i]];
      for (int step = 1; step <= amount[pending[i]]; step++) {
        for (const unsigned int m : unit) {
          const Place& pl = at.places[m];
          for (const Cell3& c : b_.cells[m]) {
            const int cell =
                cellIndex(pl.x + c.x + (step * dx_), pl.y + c.y + (step * dy_), pl.z + c.z);
            const int w = cell < 0 ? -1 : occ[idx(cell)];
            if (w < 0 || std::ranges::find(unit, static_cast<unsigned int>(w)) != unit.end()) {
              continue;
            }
            for (std::size_t j = 0; j < k; j++) {
              if (std::ranges::find(units[pending[j]], static_cast<unsigned int>(w)) !=
                  units[pending[j]].end()) {
                reach[i][j] = true;
              }
            }
          }
        }
      }
    }
    // the closure: who waits, directly or not, for whom
    for (std::size_t m = 0; m < k; m++) {
      for (std::size_t i = 0; i < k; i++) {
        for (std::size_t j = 0; j < k && reach[i][m]; j++) {
          if (reach[m][j]) {
            reach[i][j] = true;
          }
        }
      }
    }
    std::vector<bool> placed(k, false);
    for (std::size_t i = 0; i < k; i++) {
      if (placed[i] || !reach[i][i]) {
        continue;
      }
      // the cycle through pending[i]: every unit both ways reachable
      std::vector<unsigned int> cycle;
      for (std::size_t j = 0; j < k; j++) {
        if (j == i || (reach[i][j] && reach[j][i])) {
          placed[j] = true;
          cycle.insert(cycle.end(), units[pending[j]].begin(), units[pending[j]].end());
        }
      }
      std::ranges::sort(cycle);
      const std::vector<unsigned int>* best = nullptr;
      for (const unsigned int p : cycle) {
        for (const std::vector<unsigned int>& set : startSets_[p]) {
          std::vector<unsigned int> sorted = set;
          std::ranges::sort(sorted);
          if (std::ranges::includes(sorted, cycle) &&
              (best == nullptr || set.size() < best->size())) {
            best = &set;
          }
        }
      }
      if (best == nullptr) {
        continue;
      }
      // the units it touches must lie wholly in it
      std::vector<std::vector<unsigned int>> kept;
      std::size_t inside = 0;
      for (const std::vector<unsigned int>& unit : units) {
        const auto in = std::ranges::count_if(
            unit, [best](unsigned int m) { return std::ranges::find(*best, m) != best->end(); });
        if (in == 0) {
          kept.push_back(unit);
        } else if (static_cast<std::size_t>(in) == unit.size()) {
          inside += unit.size();
        }
      }
      if (inside != best->size()) {
        return false;
      }
      kept.push_back(*best);
      units = std::move(kept);
      return true;
    }
    return false;
  }

  // Groups whose pieces all move by one distance carried as one move: each
  // group the search moves as where the push starts, of several units that
  // fill it, largest first. The order is made again; when none is found the
  // units stay as they were.
  void carry(std::vector<std::vector<unsigned int>>& units, std::vector<int>& amount,
             std::vector<std::size_t>& order) const {
    if (!rules_.nested && !rules_.partialNested) {
      return;
    }
    std::vector<int> pieceAmount(b_.pieces.size(), 0);
    for (std::size_t u = 0; u < units.size(); u++) {
      for (const unsigned int m : units[u]) {
        pieceAmount[m] = amount[u];
      }
    }
    std::vector<std::vector<unsigned int>> groups;
    std::vector<std::vector<unsigned int>> seen;
    for (unsigned int p = 0; p < b_.pieces.size(); p++) {
      if (pieceAmount[p] == 0) {
        continue;
      }
      for (const std::vector<unsigned int>& set : startSets_[p]) {
        std::vector<unsigned int> sorted = set;
        std::ranges::sort(sorted);
        if (set.size() > 1 && std::ranges::find(seen, sorted) == seen.end()) {
          seen.push_back(std::move(sorted));
          groups.push_back(set);
        }
      }
    }
    std::ranges::stable_sort(groups, std::ranges::greater{}, &std::vector<unsigned int>::size);
    std::vector<std::vector<unsigned int>> next = units;
    std::vector<int> nextAmount = amount;
    bool carried = false;
    for (const std::vector<unsigned int>& g : groups) {
      const int a = pieceAmount[g.front()];
      if (std::ranges::any_of(g, [&](unsigned int m) { return pieceAmount[m] != a; })) {
        continue;
      }
      std::vector<std::size_t> inside;
      std::size_t filled = 0;
      for (std::size_t u = 0; u < next.size(); u++) {
        if (std::ranges::all_of(next[u], [&g](unsigned int m) {
              return std::ranges::find(g, m) != g.end();
            })) {
          inside.push_back(u);
          filled += next[u].size();
        }
      }
      if (filled != g.size() || inside.size() < 2) {
        continue;
      }
      std::vector<std::vector<unsigned int>> joined;
      std::vector<int> joinedAmount;
      for (std::size_t u = 0; u < next.size(); u++) {
        if (std::ranges::find(inside, u) == inside.end()) {
          joined.push_back(std::move(next[u]));
          joinedAmount.push_back(nextAmount[u]);
        }
      }
      joined.push_back(g);
      joinedAmount.push_back(a);
      next = std::move(joined);
      nextAmount = std::move(joinedAmount);
      carried = true;
    }
    if (!carried) {
      return;
    }
    // the same order rule, ties by the pieces' order
    std::vector<std::size_t> perm(next.size());
    for (std::size_t u = 0; u < perm.size(); u++) {
      perm[u] = u;
    }
    std::ranges::stable_sort(perm, {}, [&next](std::size_t u) {
      return *std::ranges::min_element(next[u]);
    });
    std::vector<std::vector<unsigned int>> sortedUnits;
    std::vector<int> sortedAmount;
    for (const std::size_t u : perm) {
      sortedUnits.push_back(next[u]);
      sortedAmount.push_back(nextAmount[u]);
    }
    std::vector<std::size_t> pending;
    for (std::size_t u = 0; u < sortedUnits.size(); u++) {
      if (sortedAmount[u] > 0) {
        pending.push_back(u);
      }
    }
    SlideState at = b_.state;
    std::vector<std::size_t> again = greedy(sortedUnits, sortedAmount, pending, at);
    if (!pending.empty()) {
      return;
    }
    units = std::move(sortedUnits);
    amount = std::move(sortedAmount);
    order = std::move(again);
  }

  // The moves of the units in order; the dragged unit's pieces as given.
  [[nodiscard]] std::vector<PlayMove> movesOf(const std::vector<std::vector<unsigned int>>& units,
                                              const std::vector<int>& amount,
                                              const std::vector<std::size_t>& order) const {
    std::vector<unsigned int> dragSorted = drag_;
    std::ranges::sort(dragSorted);
    std::vector<PlayMove> moves;
    for (const std::size_t u : order) {
      std::vector<unsigned int> sorted = units[u];
      std::ranges::sort(sorted);
      moves.push_back({sorted == dragSorted ? drag_ : units[u],
                       SlideShift{amount[u] * dx_, amount[u] * dy_, 0}});
    }
    return moves;
  }

  const PlayBoard& b_;
  const PlayRules& rules_;
  std::vector<unsigned int> drag_;
  int dx_;
  int dy_;
  int sx_ = 0;
  int sy_ = 0;
  int sz_ = 0;
  std::vector<std::vector<std::vector<unsigned int>>> startSets_;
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
