// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The relaxed puzzle's path replayed on the board (internal to the slide
/// search; docs/SLIDE-EFFICIENCY-PLAN.md, stage 8): replayRelaxed. A
/// template over the key of the board's own arrangements, compiled with
/// each key width (sliding_search_{64,128,192,256,512}.cpp), seen elsewhere
/// through the extern templates at its end.

#include "shapelogic/base/assert.h"
#include "shapelogic/solve/slide_level_search.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace sl::sliding::detail {

// What replayRelaxed made of a relaxed path: the board's path, every step a
// move of the board, and how many moves it has beyond the relaxed one.
struct RelaxedReplay {
  std::vector<SlideState> path;
  unsigned int added = 0;
};

// The path of the relaxed puzzle `relaxedPath` (SlideSettings::relaxed: D
// moves, from the start as it is to the goal; `relaxed`, the tables of that
// puzzle, tell its arrangements) replayed on the board `b` in the tables
// `form` makes, every stop told apart, into `out`: the board's path with
// the fewest moves that goes through the relaxed path's arrangements in
// order. NoFit when the board's arrangements do not fit this key.
//
// A relaxed arrangement stands for the board's arrangements with each small
// piece alone in a cell with no block at any of its stops there, and each
// of its moves is a move of one of those (checkSlideRelaxed checks it). So
// the replay goes along the relaxed path keeping each small piece at its
// real stop: the board's arrangements that stand for the relaxed path's
// k-th, each reached in the fewest moves, are a layer. A move of the board
// to an arrangement of the next relaxed one costs nothing beyond the
// relaxed path's own move; a move that keeps the relaxed arrangement (a
// small piece alone in its cell moved to another of its stops there, as a
// block or the heart that comes next needs it) is one move added. The
// relaxed model proves a piece's stops in a cell one move apart with
// nothing else in it, so a layer holds every arrangement its relaxed one
// stands for, and the relaxed path's next move is always there to make;
// the last layer holds the goal itself (a piece at the stop that fills its
// goal). The layers are searched cheapest first (each a Dijkstra search of
// moves that cost 1, begun from the arrangements the layer before reached
// at their costs): every copy of a piece is followed as the mover tells it
// (SlideMover::emitted), as chainToPath follows them.
//
// out.path has D + out.added moves. The board's fewest moves are between D
// (the relaxed puzzle's fewest, never more than the board's) and D +
// out.added (this path is one of the board's): with nothing added it is a
// path with the fewest moves.
template <class Key>
Tabled replayRelaxed(const SlideBoard& b, const TableForm& form,
                     const SlideSpace<std::uint64_t>& relaxed,
                     const std::vector<SlideState>& relaxedPath, RelaxedReplay& out) {
  const SlideNaming& naming = b.naming;
  SlideSpace<Key> s;
  if (!s.build(b.tray, b.cells, b.outlines, naming.nested, naming.partialNested, b.initial, b.goals,
               naming.likePiecesApart, naming.verticalMoves, b.stops, false, form.plainKeys,
               form.pack, form.ranked)) {
    return Tabled::NoFit;
  }
  SL_ASSERT(!relaxedPath.empty() && s.n == relaxed.n);
  const unsigned int n = s.n;
  const std::size_t moves = relaxedPath.size() - 1;

  // Each of the board's positions as the relaxed tables number it (the same
  // place), so that an arrangement of the board is told by the relaxed
  // arrangement it is one of.
  std::vector<std::vector<int>> asRelaxed(n);
  for (unsigned int i = 0; i < n; i++) {
    const PosTable& t = s.t[i];
    asRelaxed[i].resize(t.px.size());
    for (std::size_t p = 0; p < t.px.size(); p++) {
      asRelaxed[i][p] = relaxed.t[i].at(t.px[p], t.py[p], t.pz[p]);
    }
  }
  std::vector<int> scratch(n);
  const auto relaxedOf = [&](const int* rows) -> std::optional<std::uint64_t> {
    for (unsigned int i = 0; i < n; i++) {
      scratch[i] = asRelaxed[i][idx(rows[i])];
      if (scratch[i] < 0) {
        return std::nullopt;
      }
    }
    return relaxed.rankOf(scratch.data());
  };
  // the relaxed arrangement of each step of the relaxed path
  std::vector<std::uint64_t> target(moves + 1);
  for (std::size_t k = 0; k <= moves; k++) {
    for (unsigned int i = 0; i < n; i++) {
      const Place& p = relaxedPath[k].places[i];
      scratch[i] = relaxed.t[i].at(p.x, p.y, p.z);
      // (a relaxed path's every piece is at one of its places)
      SL_ASSERT(scratch[i] >= 0);
    }
    const std::optional<std::uint64_t> r = relaxed.rankOf(scratch.data());
    // a relaxed path's arrangements are the relaxed puzzle's
    SL_ASSERT(r.has_value());
    target[k] = *r;
  }
  // it begins with the start as it is
  SL_ASSERT(relaxedOf(s.startRows.data()) == target[0]);

  // The board's arrangements reached, each with the one it was reached from
  // (kNone for the start) and the moves added up to it.
  constexpr std::size_t kNone = std::numeric_limits<std::size_t>::max();
  struct Reached {
    std::vector<int> rows;
    std::size_t from = kNone;
    unsigned int added = 0;
    bool taken = false;
  };
  std::vector<Reached> reached;
  reached.push_back({s.startRows, kNone, 0, false});
  const auto keyOf = [&](const std::vector<int>& rows) { return s.canon(s.encode(rows.data())); };

  SlideMover<Key> mover(s);
  std::vector<int> next(n);
  // the moves of one arrangement: its rows after the move, and whether it
  // stays in the layer (else it is of the next)
  std::vector<std::pair<std::vector<int>, bool>> made;
  // the layer's arrangements by key, and those of the next
  std::map<Key, std::size_t> here;
  std::map<Key, std::size_t> ahead;
  here.emplace(keyOf(reached[0].rows), 0);
  std::size_t end = kNone;
  for (std::size_t k = 0; k <= moves; k++) {
    // cheapest first; ties in the order reached (the same path every run)
    std::set<std::pair<unsigned int, std::size_t>> open;
    for (const auto& [key, at] : here) {
      open.emplace(reached[at].added, at);
    }
    ahead.clear();
    while (!open.empty()) {
      const std::size_t u = open.begin()->second;
      open.erase(open.begin());
      reached[u].taken = true;
      const unsigned int cost = reached[u].added;
      const std::vector<int> from = reached[u].rows;
      made.clear();
      (void)mover.expandFrom(from.data(), [&](Key key, bool) {
        mover.emitted(key, next.data());
        const std::optional<std::uint64_t> r = relaxedOf(next.data());
        if (r == target[k]) {
          made.emplace_back(next, true);
        } else if (k < moves && r == target[k + 1]) {
          made.emplace_back(next, false);
        }
        return false;
      });
      for (auto& [rows, stays] : made) {
        const Key key = keyOf(rows);
        if (!stays) {
          // the first to reach it is the cheapest: they are taken in order
          if (!ahead.contains(key)) {
            ahead.emplace(key, reached.size());
            reached.push_back({std::move(rows), u, cost, false});
          }
          continue;
        }
        const auto it = here.find(key);
        if (it == here.end()) {
          here.emplace(key, reached.size());
          open.emplace(cost + 1, reached.size());
          reached.push_back({std::move(rows), u, cost + 1, false});
        } else if (Reached& was = reached[it->second]; !was.taken && was.added > cost + 1) {
          open.erase({was.added, it->second});
          was = {std::move(rows), u, cost + 1, false};
          open.emplace(cost + 1, it->second);
        }
      }
    }
    if (k == moves) {
      // the goal itself, reached with the fewest moves added
      for (const auto& [key, at] : here) {
        if (b.goals.all(s.stateOf(reached[at].rows.data())) &&
            (end == kNone || reached[at].added < reached[end].added ||
             (reached[at].added == reached[end].added && at < end))) {
          end = at;
        }
      }
      break;
    }
    // the relaxed path's next move is a move of one of the arrangements its
    // relaxed one stands for, and the layer holds all of them
    SL_ASSERT(!ahead.empty());
    here.swap(ahead);
  }
  // the goal's relaxed arrangement stands for the goal
  SL_ASSERT(end != kNone);

  std::vector<std::size_t> chain;
  for (std::size_t at = end; at != kNone; at = reached[at].from) {
    chain.push_back(at);
  }
  out.path.clear();
  for (std::size_t c = chain.size(); c-- > 0;) {
    out.path.push_back(s.stateOf(reached[chain[c]].rows.data()));
  }
  // every layer is a move further, and every move within one is added
  SL_ASSERT(out.path.size() == moves + 1 + reached[end].added);
  out.added = reached[end].added;
  return Tabled::Searched;
}

// Each key's replay is compiled in its own file (sliding_search_<bits>.cpp).
extern template Tabled replayRelaxed<std::uint64_t>(const SlideBoard&, const TableForm&,
                                                    const SlideSpace<std::uint64_t>&,
                                                    const std::vector<SlideState>&,
                                                    RelaxedReplay&);
extern template Tabled replayRelaxed<Key128>(const SlideBoard&, const TableForm&,
                                             const SlideSpace<std::uint64_t>&,
                                             const std::vector<SlideState>&, RelaxedReplay&);
extern template Tabled replayRelaxed<BigKey<3>>(const SlideBoard&, const TableForm&,
                                                const SlideSpace<std::uint64_t>&,
                                                const std::vector<SlideState>&, RelaxedReplay&);
extern template Tabled replayRelaxed<BigKey<4>>(const SlideBoard&, const TableForm&,
                                                const SlideSpace<std::uint64_t>&,
                                                const std::vector<SlideState>&, RelaxedReplay&);
extern template Tabled replayRelaxed<BigKey<8>>(const SlideBoard&, const TableForm&,
                                                const SlideSpace<std::uint64_t>&,
                                                const std::vector<SlideState>&, RelaxedReplay&);

}  // namespace sl::sliding::detail
