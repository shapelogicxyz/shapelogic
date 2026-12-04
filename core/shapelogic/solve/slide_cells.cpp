// SPDX-License-Identifier: GPL-3.0-or-later
// New (docs/SLIDE-EFFICIENCY-PLAN.md, stage 5): the cell model, after the
// scratch lab's Model::ranked for one board, made general and proven from
// the tables.
#include "shapelogic/solve/slide_cells.h"

#include "shapelogic/base/assert.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/solve/slide_space.h"

#include <algorithm>
#include <bit>
#include <climits>
#include <limits>
#include <numeric>
#include <utility>

namespace sl::sliding::detail {
namespace {

// The cells a position covers, as a box of tray cells.
struct Box {
  int x0 = INT_MAX;
  int y0 = INT_MAX;
  int x1 = -1;
  int y1 = -1;
};

// Each tray cell of a mask, as (x, y), to f.
template <class F>
void eachCell(const std::uint64_t* mask, std::size_t words, int trayW, int trayH, F&& f) {
  for (std::size_t w = 0; w < words; w++) {
    std::uint64_t bits = mask[w];
    while (bits != 0) {
      const auto bit = static_cast<std::size_t>(std::countr_zero(bits));
      bits &= bits - 1;
      const std::size_t at = w * 64 + bit;
      f(static_cast<int>(at % idx(trayW)), static_cast<int>((at / idx(trayW)) % idx(trayH)));
    }
  }
}

Box boxOf(const std::uint64_t* mask, std::size_t words, int trayW, int trayH) {
  Box b;
  eachCell(mask, words, trayW, trayH, [&](int x, int y) {
    b.x0 = std::min(b.x0, x);
    b.y0 = std::min(b.y0, y);
    b.x1 = std::max(b.x1, x);
    b.y1 = std::max(b.y1, y);
  });
  return b;
}

bool meets(const std::uint64_t* a, const std::uint64_t* b, std::size_t words) {
  for (std::size_t w = 0; w < words; w++) {
    if ((a[w] & b[w]) != 0) {
      return true;
    }
  }
  return false;
}

// Whether every cell of a is one of b.
bool liesIn(const std::uint64_t* a, const std::uint64_t* b, std::size_t words) {
  for (std::size_t w = 0; w < words; w++) {
    if ((a[w] & ~b[w]) != 0) {
      return false;
    }
  }
  return true;
}

// a *= b; false when the product passes 64 bits.
bool times(std::uint64_t& a, std::uint64_t b) {
  if (b != 0 && a > std::numeric_limits<std::uint64_t>::max() / b) {
    return false;
  }
  a *= b;
  return true;
}

std::string pieceName(std::size_t i) { return "piece " + std::to_string(i + 1); }

std::unexpected<std::string> none(std::string why) { return std::unexpected(std::move(why)); }

// The joint places of the blocks of several cells: every place of each, in
// the order of their stops, where no two fill one cell and the copies of a
// block come in rising order of their stops.
struct JointWalk {
  const std::vector<std::vector<int>>& placesOf;  // each wide block's places
  const std::vector<int>& prev;                   // its previous copy, or -1
  const std::vector<std::uint64_t>& cellsOf;      // each place's cells
  const std::vector<std::size_t>& stride;
  std::vector<int>& jointPlace;
  std::vector<std::uint64_t>& jointCells;
  std::vector<int>& jointOf;
  std::vector<int> chosen;  // the stop number chosen for each wide block
  std::vector<int> place;   // and its place

  void walk(std::size_t j, std::uint64_t used, std::size_t dense) {
    if (j == placesOf.size()) {
      jointOf[dense] = asInt(jointCells.size());
      jointCells.push_back(used);
      jointPlace.insert(jointPlace.end(), place.begin(), place.end());
      return;
    }
    const std::vector<int>& mine = placesOf[j];
    for (std::size_t a = 0; a < mine.size(); a++) {
      if (prev[j] >= 0 && asInt(a) <= chosen[idx(prev[j])]) {
        continue;
      }
      const std::uint64_t cells = cellsOf[idx(mine[a])];
      if ((cells & used) != 0) {
        continue;
      }
      chosen[j] = asInt(a);
      place[j] = mine[a];
      walk(j + 1, used | cells, dense + a * stride[j]);
    }
  }
};

}  // namespace

std::array<int, 2> floorCorner(const Voxel& tray) {
  const int W = asInt(tray.getX());
  const int H = asInt(tray.getY());
  const int D = asInt(tray.getZ());
  int floorX = W;
  int floorY = H;
  for (int z = 0; z < D; z++) {
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        if (isFloor(tray, x, y, z)) {
          floorX = std::min(floorX, x);
          floorY = std::min(floorY, y);
        }
      }
    }
  }
  return {floorX, floorY};
}

#ifdef __SIZEOF_INT128__
namespace {

// Exact division by r, 1 to 64, of a number it divides (CellModel::share):
// the number shifted by r's factors of 2, times the inverse of the odd part
// modulo 2^64, with no division. The ranks of a long search are made a
// billion times over, and a division costs as much as the rest of a cell.
struct ExactDivisors {
  std::array<unsigned int, CellModel::kMaxCells + 1> shift{};
  std::array<std::uint64_t, CellModel::kMaxCells + 1> inverse{};
  constexpr ExactDivisors() {
    for (std::uint64_t r = 1; r <= CellModel::kMaxCells; r++) {
      std::uint64_t odd = r;
      unsigned int s = 0;
      while ((odd & 1U) == 0) {
        odd >>= 1U;
        s++;
      }
      // Newton's steps: each doubles the bits an odd number's inverse is
      // right to, from the 3 that odd itself is
      std::uint64_t inv = odd;
      for (int k = 0; k < 5; k++) {
        inv *= 2 - odd * inv;
      }
      shift[r] = s;
      inverse[r] = inv;
    }
  }
};
constexpr ExactDivisors kExact;

}  // namespace
#endif

std::uint64_t CellModel::share(std::uint64_t p, std::uint64_t c, std::uint64_t r) {
  if (c == 0) {
    return 0;
  }
  // a share of r items: none of the counts is above it
  SL_ASSERT(c <= r && r <= kMaxCells);
#ifdef __SIZEOF_INT128__
  // p * c is r times a number below 2^64: so shifted by r's twos it is the
  // odd part times that number, which is below 2^70, and its low 64 bits
  // times the odd part's inverse give it
  __extension__ using Wide = unsigned __int128;
  const Wide all = static_cast<Wide>(p) * c;
  return static_cast<std::uint64_t>(all >> kExact.shift[r]) * kExact.inverse[r];
#else
  // p * c / r is whole and c / g, r / g share no factor, so r / g divides p
  const std::uint64_t g = std::gcd(c, r);
  const std::uint64_t below = r / g;
  SL_ASSERT(p % below == 0);
  return (p / below) * (c / g);
#endif
}

std::expected<CellModel, std::string> CellModel::make(const CellBoard& board, bool relaxed) {
  SL_ASSERT(board.tables != nullptr && board.copies != nullptr);
  const std::vector<PosTable>& t = *board.tables;
  const std::size_t n = t.size();
  const std::size_t words = board.words;
  const int g = board.grid;
  const int ox = board.originX;
  const int oy = board.originY;
  if (g <= 1) {
    return none("the board has no grid of cells (optimized paths)");
  }
  if (board.trayD != 1) {
    return none("the tray is more than one layer deep");
  }
  if (n == 0 || n > kMaxPieces) {
    return none("the board has more than 64 pieces");
  }
  const int across = (board.trayW - ox + g - 1) / g;
  const int down = (board.trayH - oy + g - 1) / g;
  if (across <= 0 || down <= 0) {
    return none("the tray has no floor");
  }
  const auto gridCell = [&](int x, int y) { return ((y - oy) / g) * across + (x - ox) / g; };
  const auto maskOf = [&](std::size_t i, std::size_t k) { return &t[i].mask[k * words]; };
  const auto isStop = [&](std::size_t i, std::size_t k) { return k < t[i].real && t[i].rest[k] != 0; };

  CellModel m;
  m.n_ = n;
  m.relaxed_ = relaxed;
  m.kind_.assign(n, Kind::Small);

  // Each piece's kind, and the grid cells each stop of a block fills or a
  // small piece lies in. A block's stops fill whole cells, so it has one
  // stop in a cell at most; a small piece's lie inside a cell.
  std::vector<std::vector<std::vector<int>>> filled(n);
  std::vector<std::vector<int>> inside(n);
  std::vector<char> used(idx(across * down), 0);
  for (std::size_t i = 0; i < n; i++) {
    const PosTable& p = t[i];
    bool any = false;
    bool aligned = true;
    bool within = true;
    for (std::size_t k = 0; k < p.real; k++) {
      if (!isStop(i, k)) {
        continue;
      }
      any = true;
      const Box b = boxOf(maskOf(i, k), words, board.trayW, board.trayH);
      if (b.x1 < 0) {
        return none(pieceName(i) + " covers no cell at a stop");
      }
      aligned = aligned && (b.x0 - ox) % g == 0 && (b.y0 - oy) % g == 0 &&
                (b.x1 + 1 - ox) % g == 0 && (b.y1 + 1 - oy) % g == 0;
      within = within && (b.x0 - ox) / g == (b.x1 - ox) / g && (b.y0 - oy) / g == (b.y1 - oy) / g;
    }
    if (!any) {
      return none(pieceName(i) + " has no stop");
    }
    if (aligned) {
      if (!p.members.empty()) {
        return none(pieceName(i) + " fills whole cells and has loose stops");
      }
      filled[i].resize(p.real);
      std::size_t size = 0;
      for (std::size_t k = 0; k < p.real; k++) {
        if (!isStop(i, k)) {
          continue;
        }
        std::vector<int>& cells = filled[i][k];
        eachCell(maskOf(i, k), words, board.trayW, board.trayH,
                 [&](int x, int y) { cells.push_back(gridCell(x, y)); });
        std::sort(cells.begin(), cells.end());
        cells.erase(std::unique(cells.begin(), cells.end()), cells.end());
        size = cells.size();
        for (const int c : cells) {
          used[idx(c)] = 1;
        }
      }
      m.kind_[i] = size == 1 ? Kind::Block : Kind::Wide;
    } else if (within) {
      m.kind_[i] = Kind::Small;
      inside[i].assign(p.px.size(), -1);
      for (std::size_t k = 0; k < p.real; k++) {
        if (isStop(i, k)) {
          const Box b = boxOf(maskOf(i, k), words, board.trayW, board.trayH);
          inside[i][k] = gridCell(b.x0, b.y0);
          used[idx(inside[i][k])] = 1;
        }
      }
      // a loose position stands for stops inside one cell (buildLoose)
      for (std::size_t k = p.real; k < p.px.size(); k++) {
        const std::vector<int>& members = p.members[k - p.real];
        const int c = inside[i][idx(members[0])];
        for (const int s : members) {
          if (inside[i][idx(s)] != c || c < 0) {
            return none(pieceName(i) + " has loose stops in more than one cell");
          }
        }
        inside[i][k] = c;
      }
    } else {
      return none(pieceName(i) + " lies across cells of the grid");
    }
  }

  // The cells: those a block may fill or a small piece lie in.
  std::vector<int> cellOfGrid(used.size(), -1);
  for (std::size_t c = 0; c < used.size(); c++) {
    if (used[c] != 0) {
      if (m.cells_ == kMaxCells) {
        return none("the board has more than 64 cells");
      }
      cellOfGrid[c] = asInt(m.cells_++);
    }
  }
  const std::size_t N = m.cells_;

  // The places of the blocks.
  m.placeOf_.assign(n, {});
  m.blockAt_.assign(n * N, -1);
  std::vector<std::vector<int>> widePlaces;
  for (std::size_t i = 0; i < n; i++) {
    if (m.kind_[i] == Kind::Small) {
      continue;
    }
    m.blocks_.push_back(static_cast<unsigned int>(i));
    m.placeOf_[i].assign(t[i].px.size(), -1);
    std::vector<int> mine;
    for (std::size_t k = 0; k < t[i].real; k++) {
      if (!isStop(i, k)) {
        continue;
      }
      std::uint64_t cells = 0;
      for (const int c : filled[i][k]) {
        cells |= std::uint64_t{1} << cellOfGrid[idx(c)];
      }
      const int place = asInt(m.places_++);
      m.placePiece_.push_back(static_cast<unsigned int>(i));
      m.placeRow_.push_back(asInt(k));
      m.placeCells_.push_back(cells);
      m.placeIndex_.push_back(asInt(mine.size()));
      m.placeOf_[i][k] = place;
      mine.push_back(place);
      if (m.kind_[i] == Kind::Block) {
        const auto c = static_cast<std::size_t>(std::countr_zero(cells));
        if (m.blockAt_[i * N + c] >= 0) {
          return none(pieceName(i) + " has two stops in one cell");
        }
        m.blockAt_[i * N + c] = asInt(k);
      }
    }
    if (m.kind_[i] == Kind::Wide) {
      m.wide_.push_back(static_cast<unsigned int>(i));
      widePlaces.push_back(std::move(mine));
    }
  }

  // No two blocks in one cell: wherever two places share a cell, the
  // blocks there lie on one another.
  for (std::size_t a = 0; a < m.places_; a++) {
    for (std::size_t b = a + 1; b < m.places_; b++) {
      const unsigned int pa = m.placePiece_[a];
      const unsigned int pb = m.placePiece_[b];
      if (pa != pb && (m.placeCells_[a] & m.placeCells_[b]) != 0 &&
          !meets(maskOf(pa, idx(m.placeRow_[a])), maskOf(pb, idx(m.placeRow_[b])), words)) {
        return none(pieceName(pa) + " and " + pieceName(pb) + ", blocks, fit one cell together");
      }
    }
  }

  // The small pieces and their stops in each cell, the loose position last.
  for (std::size_t i = 0; i < n; i++) {
    if (m.kind_[i] == Kind::Small) {
      m.smalls_.push_back(static_cast<unsigned int>(i));
    }
  }
  const std::size_t S = m.smalls_.size();
  m.cellOf_.assign(S, {});
  m.localOf_.assign(S, {});
  m.local_.assign(S * N, {});
  std::size_t most = 0;
  for (std::size_t k = 0; k < S; k++) {
    const unsigned int i = m.smalls_[k];
    m.cellOf_[k].assign(t[i].px.size(), -1);
    m.localOf_[k].assign(t[i].px.size(), -1);
    for (std::size_t r = 0; r < t[i].px.size(); r++) {
      if (inside[i][r] < 0) {
        continue;
      }
      const int c = cellOfGrid[idx(inside[i][r])];
      std::vector<int>& list = m.local_[k * N + idx(c)];
      m.cellOf_[k][r] = c;
      m.localOf_[k][r] = asInt(list.size());
      list.push_back(asInt(r));
      most = std::max(most, list.size());
    }
  }
  m.stopBase_ = most + 1;

  // Relaxed: a small piece in an empty cell is at any of its stops there.
  // With two or more it has its loose position in the cell, which stands
  // for them all (the last of the list), and they are one move apart with
  // nothing else in the cell: joined by steps that stay inside it.
  if (relaxed) {
    std::vector<int> within;
    std::vector<int> queue;
    std::vector<char> seen;
    for (std::size_t k = 0; k < S; k++) {
      const unsigned int i = m.smalls_[k];
      const PosTable& p = t[i];
      // the grid cell each position lies inside, a stop or not (-1: none)
      within.assign(p.real, -1);
      for (std::size_t r = 0; r < p.real; r++) {
        const Box b = boxOf(maskOf(i, r), words, board.trayW, board.trayH);
        if (b.x1 >= 0 && (b.x0 - ox) / g == (b.x1 - ox) / g && (b.y0 - oy) / g == (b.y1 - oy) / g) {
          within[r] = gridCell(b.x0, b.y0);
        }
      }
      for (std::size_t c = 0; c < N; c++) {
        const std::vector<int>& list = m.local_[k * N + c];
        const auto stops = static_cast<std::size_t>(
            std::count_if(list.begin(), list.end(), [&](int r) { return idx(r) < p.real; }));
        if (stops < 2) {
          continue;
        }
        if (idx(list.back()) < p.real) {
          return none(pieceName(i) + " has stops in one cell that are not searched as one");
        }
        const int cell = within[idx(list[0])];
        seen.assign(p.real, 0);
        queue.assign(1, list[0]);
        seen[idx(list[0])] = 1;
        for (std::size_t head = 0; head < queue.size(); head++) {
          for (const int nb : p.next[idx(queue[head])]) {
            if (nb >= 0 && seen[idx(nb)] == 0 && within[idx(nb)] == cell) {
              seen[idx(nb)] = 1;
              queue.push_back(nb);
            }
          }
        }
        for (const int r : list) {
          if (idx(r) < p.real && seen[idx(r)] == 0) {
            return none(pieceName(i) + " has stops in one cell that are not one move apart");
          }
        }
      }
    }
    // A small piece in a cell with no block is nested in none: the relaxed
    // moves take it as a piece alone, anywhere in its cell, and a block as
    // holding only what sits in the cells it fills. So no stop of a small
    // piece lies inside the outline of a block in a cell the block does not
    // fill (a block that goes round a cell: a U, a C, an H, a ring), or the
    // block would carry the piece from that stop. (Without nested slides
    // the tables have no outlines, and nothing is carried.)
    for (std::size_t p = 0; p < m.places_; p++) {
      const unsigned int block = m.placePiece_[p];
      if (t[block].outline.empty()) {
        continue;
      }
      const std::uint64_t* outline = &t[block].outline[idx(m.placeRow_[p]) * words];
      for (std::size_t c = 0; c < N; c++) {
        if (((m.placeCells_[p] >> c) & 1U) != 0) {
          continue;
        }
        for (std::size_t k = 0; k < S; k++) {
          const unsigned int small = m.smalls_[k];
          for (const int r : m.local_[k * N + c]) {
            if (idx(r) < t[small].real && liesIn(maskOf(small, idx(r)), outline, words)) {
              return none(pieceName(small) + " fits inside the outline of " + pieceName(block) +
                          " in a cell that block does not fill");
            }
          }
        }
      }
    }
  }

  // No two small pieces in one cell: every stop of one there lies on every
  // stop of the other.
  for (std::size_t a = 0; a < S; a++) {
    for (std::size_t b = a + 1; b < S; b++) {
      const unsigned int pa = m.smalls_[a];
      const unsigned int pb = m.smalls_[b];
      for (std::size_t c = 0; c < N; c++) {
        for (const int ra : m.local_[a * N + c]) {
          for (const int rb : m.local_[b * N + c]) {
            if (idx(ra) < t[pa].real && idx(rb) < t[pb].real &&
                !meets(maskOf(pa, idx(ra)), maskOf(pb, idx(rb)), words)) {
              return none(pieceName(pa) + " and " + pieceName(pb) +
                          ", small pieces, fit one cell together");
            }
          }
        }
      }
    }
  }

  // In a cell of a block a small piece has one stop at most, the block's
  // pocket: every other stop there lies on the block. (A loose position is
  // never one: it stands for two stops or more, so for one on the block.)
  if (S * m.places_ * N > kMaxPocketTable) {
    return none("the board has too many places for a table of its pockets");
  }
  m.pocket_.assign(S * m.places_ * N, -1);
  for (std::size_t p = 0; p < m.places_; p++) {
    const unsigned int block = m.placePiece_[p];
    const std::uint64_t* blockMask = maskOf(block, idx(m.placeRow_[p]));
    for (std::size_t c = 0; c < N; c++) {
      if (((m.placeCells_[p] >> c) & 1U) == 0) {
        continue;
      }
      for (std::size_t k = 0; k < S; k++) {
        const unsigned int small = m.smalls_[k];
        int found = -1;
        for (const int r : m.local_[k * N + c]) {
          if (idx(r) < t[small].real && !meets(maskOf(small, idx(r)), blockMask, words)) {
            if (found >= 0) {
              return none(pieceName(small) + " has two stops in a cell of " + pieceName(block));
            }
            found = r;
          }
        }
        m.pocket_[(k * m.places_ + p) * N + c] = found;
      }
    }
  }

  // Each piece's first cell at each of its positions.
  m.first_.assign(n, {});
  for (std::size_t i = 0; i < n; i++) {
    m.first_[i].assign(t[i].px.size(), -1);
    if (m.kind_[i] != Kind::Small) {
      for (std::size_t r = 0; r < m.placeOf_[i].size(); r++) {
        if (m.placeOf_[i][r] >= 0) {
          m.first_[i][r] = std::countr_zero(m.placeCells_[idx(m.placeOf_[i][r])]);
        }
      }
    }
  }
  for (std::size_t k = 0; k < S; k++) {
    m.first_[m.smalls_[k]] = m.cellOf_[k];
  }

  // The copies: one kind of the permutation for the blocks of one cell, in
  // rising order for the others.
  std::vector<int> groupOf(n, -1);
  for (std::size_t gi = 0; gi < board.copies->size(); gi++) {
    for (const unsigned int i : (*board.copies)[gi]) {
      groupOf[i] = asInt(gi);
    }
  }
  m.kindOf_.assign(n, -1);
  for (std::size_t i = 0; i < n; i++) {
    if (m.kind_[i] != Kind::Block || m.kindOf_[i] >= 0) {
      continue;
    }
    std::vector<unsigned int> kindPieces{static_cast<unsigned int>(i)};
    if (groupOf[i] >= 0) {
      kindPieces = (*board.copies)[idx(groupOf[i])];
    }
    for (const unsigned int j : kindPieces) {
      if (m.kind_[j] != Kind::Block) {
        return none("copies of " + pieceName(i) + " are of other kinds");
      }
      m.kindOf_[j] = asInt(m.kinds_.size());
    }
    m.kindCount_.push_back(kindPieces.size());
    m.kinds_.push_back(std::move(kindPieces));
  }
  const auto previousCopy = [&](const std::vector<unsigned int>& list) {
    std::vector<int> prev(list.size(), -1);
    for (std::size_t a = 0; a < list.size(); a++) {
      for (std::size_t b = a; b-- > 0;) {
        if (groupOf[list[a]] >= 0 && groupOf[list[b]] == groupOf[list[a]]) {
          prev[a] = asInt(b);
          break;
        }
      }
    }
    return prev;
  };
  m.widePrev_ = previousCopy(m.wide_);
  m.smallPrev_ = previousCopy(m.smalls_);

  // The joint places of the blocks of several cells.
  std::size_t span = 1;
  m.wideStride_.assign(m.wide_.size(), 0);
  for (std::size_t j = m.wide_.size(); j-- > 0;) {
    m.wideStride_[j] = span;
    span *= widePlaces[j].size();
    if (span > kMaxJointSpan) {
      return none("the blocks of several cells have too many places together");
    }
  }
  m.jointOf_.assign(span, -1);
  JointWalk walk{widePlaces,   m.widePrev_,   m.placeCells_, m.wideStride_,
                 m.jointPlace_, m.jointCells_, m.jointOf_,   std::vector<int>(m.wide_.size(), 0),
                 std::vector<int>(m.wide_.size(), 0)};
  walk.walk(0, 0, 0);
  m.joints_ = m.jointCells_.size();
  if (m.joints_ == 0) {
    return none("the blocks of several cells have no places together");
  }
  // each joint fills as many cells: the blocks' cells, none shared
  const int wideCells = std::popcount(m.jointCells_[0]);
  m.free_ = N - idx(wideCells);

  // The permutation of the other cells: the blocks of one cell and the
  // empty cells.
  std::uint64_t ones = 0;
  for (const std::uint64_t c : m.kindCount_) {
    ones += c;
  }
  if (ones > m.free_) {
    return none("the board has more blocks than cells");
  }
  m.empty_ = m.free_ - ones;
  m.emptyKind_ = m.kinds_.size();
  m.kindCount_.push_back(m.empty_);
  // the multinomial, as the ways to choose each kind's cells from those
  // left (each binomial of at most 64 fits 64 bits)
  std::vector<std::vector<std::uint64_t>> choose(kMaxCells + 1);
  for (std::size_t a = 0; a <= kMaxCells; a++) {
    choose[a].assign(a + 1, 1);
    for (std::size_t b = 1; b < a; b++) {
      choose[a][b] = choose[a - 1][b - 1] + choose[a - 1][b];
    }
  }
  const std::string tooMany = "the arrangements number more than 2^64";
  std::size_t left = m.free_;
  m.perms_ = 1;
  for (const std::uint64_t c : m.kindCount_) {
    if (!times(m.perms_, choose[left][static_cast<std::size_t>(c)])) {
      return none(tooMany);
    }
    left -= c;
  }

  std::uint64_t count = m.joints_;
  if (!times(count, m.perms_)) {
    return none(tooMany);
  }
  for (std::size_t k = 0; k < S; k++) {
    if (!times(count, N)) {
      return none(tooMany);
    }
  }
  m.relaxedBits_ = bitsFor(count);
  if (relaxed) {
    // no digits for the empty cells; the ways to place the small pieces in
    // them, which the moves go through one by one, must stay few
    std::uint64_t places = 1;
    for (std::size_t e = 0; e < m.empty_; e++) {
      if (!times(places, std::max<std::uint64_t>(m.stopBase_ - 1, 1)) ||
          places > kMaxRelaxedPlaces) {
        return none("the small pieces in the empty cells can be placed in too many ways");
      }
    }
    m.count_ = count;
    m.bits_ = m.relaxedBits_;
    return m;
  }
  for (std::size_t e = 0; e < m.empty_; e++) {
    // (the divisor is no more than the count, so it fits where that does)
    if (!times(count, m.stopBase_) || !times(m.relaxedDiv_, m.stopBase_)) {
      return none(tooMany);
    }
  }
  m.count_ = count;
  m.bits_ = bitsFor(count);
  return m;
}

bool CellModel::blockRank(const int* rows, Blocks& out) const {
  const std::size_t N = cells_;
  // the place of the block in each cell, -1 for none
  std::array<int, kMaxCells>& owner = out.owner;
  owner.fill(-1);
  std::uint64_t taken = 0;
  for (const unsigned int i : blocks_) {
    const int row = rows[i];
    if (row < 0 || idx(row) >= placeOf_[i].size() || placeOf_[i][idx(row)] < 0) {
      return false;
    }
    const int place = placeOf_[i][idx(row)];
    std::uint64_t cells = placeCells_[idx(place)];
    if ((cells & taken) != 0) {
      return false;
    }
    taken |= cells;
    while (cells != 0) {
      owner[idx(std::countr_zero(cells))] = place;
      cells &= cells - 1;
    }
  }

  // the joint place of the blocks of several cells
  std::array<int, kMaxPieces> at{};
  for (std::size_t j = 0; j < wide_.size(); j++) {
    at[j] = placeIndex_[idx(placeOf_[wide_[j]][idx(rows[wide_[j]])])];
    // the copies in rising order
    for (std::size_t b = j; widePrev_[b] >= 0 && at[idx(widePrev_[b])] > at[b];) {
      std::swap(at[idx(widePrev_[b])], at[b]);
      b = idx(widePrev_[b]);
    }
  }
  std::size_t dense = 0;
  for (std::size_t j = 0; j < wide_.size(); j++) {
    dense += idx(at[j]) * wideStride_[j];
  }
  const int joint = jointOf_[dense];
  if (joint < 0) {
    return false;
  }
  const std::uint64_t wideCells = jointCells_[idx(joint)];

  // the permutation of the other cells, lexicographic among those of the
  // same kinds
  std::array<std::uint64_t, kMaxCells + 1> left{};
  std::copy(kindCount_.begin(), kindCount_.end(), left.begin());
  std::array<int, kMaxCells>& emptyAt = out.emptyAt;
  std::uint64_t perms = perms_;
  std::uint64_t remaining = free_;
  std::uint64_t perm = 0;
  int empties = 0;
  for (std::size_t c = 0; c < N; c++) {
    emptyAt[c] = -1;
    if (((wideCells >> c) & 1U) != 0) {
      continue;
    }
    const std::size_t kind =
        owner[c] >= 0 ? idx(kindOf_[placePiece_[idx(owner[c])]]) : emptyKind_;
    if (left[kind] == 0) {
      return false;
    }
    std::uint64_t before = 0;
    for (std::size_t k = 0; k < kind; k++) {
      before += left[k];
    }
    perm += share(perms, before, remaining);
    perms = share(perms, left[kind], remaining);
    left[kind]--;
    remaining--;
    if (kind == emptyKind_) {
      emptyAt[c] = empties++;
    }
  }
  out.top = static_cast<std::uint64_t>(joint) * perms_ + perm;
  return true;
}

std::optional<std::uint64_t> CellModel::smallRank(const Blocks& blocks, const int* rows) const {
  const std::size_t N = cells_;
  const std::array<int, kMaxCells>& owner = blocks.owner;
  // the small pieces: their cells, and their stops in the empty cells
  std::array<int, kMaxPieces> digit{};
  std::array<std::uint64_t, kMaxCells> stop{};
  std::uint64_t smallIn = 0;
  for (std::size_t k = 0; k < smalls_.size(); k++) {
    const int row = rows[smalls_[k]];
    if (row < 0 || idx(row) >= cellOf_[k].size() || cellOf_[k][idx(row)] < 0) {
      return std::nullopt;
    }
    const auto c = idx(cellOf_[k][idx(row)]);
    if (((smallIn >> c) & 1U) != 0) {
      return std::nullopt;
    }
    smallIn |= std::uint64_t{1} << c;
    if (owner[c] >= 0) {
      // (relaxed: at any position in the cell, where the block has a pocket
      // for it)
      const int in = pocket(k, owner[c], c);
      if (relaxed_ ? in < 0 : in != row) {
        return std::nullopt;
      }
    } else if (blocks.emptyAt[c] >= 0) {
      stop[idx(blocks.emptyAt[c])] = 1 + static_cast<std::uint64_t>(localOf_[k][idx(row)]);
    } else {
      // (a cell of the blocks of several cells that none of them fills:
      // there is none, as a joint fills its cells)
      return std::nullopt;
    }
    digit[k] = asInt(c);
    for (std::size_t b = k; smallPrev_[b] >= 0 && digit[idx(smallPrev_[b])] > digit[b];) {
      std::swap(digit[idx(smallPrev_[b])], digit[b]);
      b = idx(smallPrev_[b]);
    }
  }

  std::uint64_t r = blocks.top;
  for (std::size_t k = 0; k < smalls_.size(); k++) {
    r = r * N + static_cast<std::uint64_t>(digit[k]);
  }
  if (relaxed_) {
    return r;
  }
  for (std::size_t e = 0; e < empty_; e++) {
    r = r * stopBase_ + stop[e];
  }
  return r;
}

std::optional<std::uint64_t> CellModel::rank(const int* rows) const {
  Blocks blocks;
  if (!blockRank(rows, blocks)) {
    return std::nullopt;
  }
  return smallRank(blocks, rows);
}

bool CellModel::unrank(std::uint64_t r, int* rows) const {
  if (r >= count_) {
    return false;
  }
  const std::size_t N = cells_;
  std::array<std::uint64_t, kMaxCells> stop{};
  for (std::size_t e = empty_; !relaxed_ && e-- > 0;) {
    stop[e] = r % stopBase_;
    r /= stopBase_;
  }
  std::array<int, kMaxPieces> digit{};
  for (std::size_t k = smalls_.size(); k-- > 0;) {
    digit[k] = static_cast<int>(r % N);
    r /= N;
  }
  std::uint64_t perm = r % perms_;
  const std::uint64_t joint = r / perms_;

  std::array<int, kMaxCells> owner{};
  owner.fill(-1);
  const std::uint64_t wideCells = jointCells_[joint];
  for (std::size_t j = 0; j < wide_.size(); j++) {
    const int place = jointPlace_[joint * wide_.size() + j];
    rows[wide_[j]] = placeRow_[idx(place)];
    std::uint64_t cells = placeCells_[idx(place)];
    while (cells != 0) {
      owner[idx(std::countr_zero(cells))] = place;
      cells &= cells - 1;
    }
  }

  std::array<std::uint64_t, kMaxCells + 1> left{};
  std::copy(kindCount_.begin(), kindCount_.end(), left.begin());
  std::array<std::size_t, kMaxCells + 1> next{};
  std::array<int, kMaxCells> emptyAt{};
  std::uint64_t perms = perms_;
  std::uint64_t remaining = free_;
  int empties = 0;
  for (std::size_t c = 0; c < N; c++) {
    if (((wideCells >> c) & 1U) != 0) {
      continue;
    }
    std::size_t kind = kindCount_.size();
    for (std::size_t k = 0; k < kindCount_.size(); k++) {
      const std::uint64_t ways = share(perms, left[k], remaining);
      if (perm < ways) {
        kind = k;
        perms = ways;
        break;
      }
      perm -= ways;
    }
    if (kind == kindCount_.size()) {
      return false;
    }
    left[kind]--;
    remaining--;
    emptyAt[c] = -1;
    if (kind == emptyKind_) {
      emptyAt[c] = empties++;
      continue;
    }
    const unsigned int piece = kinds_[kind][next[kind]++];
    const int row = blockAt_[piece * N + c];
    if (row < 0) {
      return false;
    }
    rows[piece] = row;
    owner[c] = placeOf_[piece][idx(row)];
  }

  std::uint64_t smallIn = 0;
  std::uint64_t told = 0;
  for (std::size_t k = 0; k < smalls_.size(); k++) {
    if (smallPrev_[k] >= 0 && digit[idx(smallPrev_[k])] >= digit[k]) {
      return false;
    }
    const auto c = idx(digit[k]);
    if (((smallIn >> c) & 1U) != 0) {
      return false;
    }
    smallIn |= std::uint64_t{1} << c;
    int row = -1;
    if (owner[c] >= 0) {
      row = pocket(k, owner[c], c);
    } else if (((wideCells >> c) & 1U) == 0) {
      const auto e = idx(emptyAt[c]);
      const std::vector<int>& list = local_[k * N + c];
      if (relaxed_) {
        // anywhere in the cell: its loose position there, or its only stop
        row = list.empty() ? -1 : list.back();
      } else if (stop[e] != 0 && stop[e] <= list.size()) {
        row = list[static_cast<std::size_t>(stop[e] - 1)];
        told |= std::uint64_t{1} << e;
      }
    }
    if (row < 0) {
      return false;
    }
    rows[smalls_[k]] = row;
  }
  // every stop told is a small piece's
  for (std::size_t e = 0; e < empty_; e++) {
    if (stop[e] != 0 && ((told >> e) & 1U) == 0) {
      return false;
    }
  }
  return true;
}

void CellModel::settle(int* rows) const {
  const std::size_t N = cells_;
  std::array<int, kMaxCells> owner{};
  owner.fill(-1);
  for (const unsigned int i : blocks_) {
    const int row = rows[i];
    if (row < 0 || idx(row) >= placeOf_[i].size() || placeOf_[i][idx(row)] < 0) {
      continue;
    }
    const int place = placeOf_[i][idx(row)];
    std::uint64_t cells = placeCells_[idx(place)];
    while (cells != 0) {
      owner[idx(std::countr_zero(cells))] = place;
      cells &= cells - 1;
    }
  }
  for (std::size_t k = 0; k < smalls_.size(); k++) {
    int& row = rows[smalls_[k]];
    if (row < 0 || idx(row) >= cellOf_[k].size() || cellOf_[k][idx(row)] < 0) {
      continue;
    }
    const auto c = idx(cellOf_[k][idx(row)]);
    const std::vector<int>& list = local_[k * N + c];
    const int to = owner[c] >= 0 ? pocket(k, owner[c], c) : list.empty() ? -1 : list.back();
    if (to >= 0) {
      row = to;
    }
  }
}

std::string CellModel::describe() const {
  std::size_t ones = 0;
  for (const Kind k : kind_) {
    ones += k == Kind::Block ? 1 : 0;
  }
  return std::to_string(cells_) + " cells: " + std::to_string(ones) + " blocks of one cell, " +
         std::to_string(wide_.size()) + " of several (" + std::to_string(joints_) +
         " places together), " + std::to_string(smalls_.size()) + " small pieces (" +
         std::to_string(stopBase_ - 1) + " stops in a cell at most), " + std::to_string(empty_) +
         " empty cells; a board in " + std::to_string(bits_) + " bits (" +
         (relaxed_ ? std::string("relaxed: the stops in the empty cells are not told)")
                   : std::to_string(relaxedBits_) + " without the stops in the empty cells)");
}

}  // namespace sl::sliding::detail
