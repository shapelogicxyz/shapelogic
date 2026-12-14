// SPDX-License-Identifier: GPL-3.0-or-later
//
// tray_brute: the slow, sure answer that tray_lab's searches are checked
// against (check.py). It shares no geometry with tray_lab: every piece is
// drawn on a raster of triangles (each lattice square cut in four by its
// diagonals, which a beveled piece's edges always follow), every lattice
// position of every piece is tried, and the packings are sorted afterwards.
// From tmp/rect-tray/check_bevel.py of the prototype. Small trays only.
//
// Usage: tray_brute W H TURN w1 h1 b1 w2 h2 b2 ...   (lattice steps)
// Prints:
//   lattice N                      every way the pieces lie apart on the lattice
//   settled N                      of those, no piece can move a step down or left
//   pinned N                       and no piece can move a step right then a step down
//   components N                   groups of lattice packings joined by one-step moves
//   components_without_settled N   must be 0: pushing down and left ends somewhere
//   components_without_pinned N    must be 0 if "pinned" loses no arrangement
//   S x y w h ...                  each settled packing, the pieces in the given order
//   P x y w h ...                  each pinned packing
// Copies of a size are told apart by their order in (y, x) only.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr int kWords = 16;  // 1024 triangles: a tray of up to 256 squares
using Mask = std::array<std::uint64_t, kWords>;

struct Piece {
  int w, h, b;
  int prevCopy = -1;
};

struct Pos {
  int o, x, y;
};

int W, H;
bool turn;
std::vector<Piece> pieces;
std::vector<Mask> maskCache;
std::vector<char> maskKnown;

bool meets(const Mask& a, const Mask& b) {
  for (int k = 0; k < kWords; ++k) {
    if (a[k] & b[k]) return true;
  }
  return false;
}

void add(Mask& a, const Mask& b) {
  for (int k = 0; k < kWords; ++k) a[k] |= b[k];
}

/// The triangles piece i covers at (x, y), turned when o is 1.
const Mask& maskOf(int i, const Pos& p) {
  const std::size_t slot = ((static_cast<std::size_t>(i) * 2 + p.o) * H + p.y) * W + p.x;
  if (maskKnown[slot]) return maskCache[slot];
  const int w = p.o ? pieces[i].h : pieces[i].w;
  const int h = p.o ? pieces[i].w : pieces[i].h;
  const int c = 6 * pieces[i].b;
  static const int centers[4][2] = {{3, 1}, {3, 5}, {1, 3}, {5, 3}};  // in sixths of a square
  Mask m{};
  for (int cy = 0; cy < h; ++cy) {
    for (int cx = 0; cx < w; ++cx) {
      for (int t = 0; t < 4; ++t) {
        const int px = 6 * cx + centers[t][0], py = 6 * cy + centers[t][1];
        if (px + py < c || (6 * w - px) + py < c) continue;
        if (px + (6 * h - py) < c || (6 * w - px) + (6 * h - py) < c) continue;
        const int bit = 4 * ((p.y + cy) * W + p.x + cx) + t;
        m[bit / 64] |= std::uint64_t{1} << (bit % 64);
      }
    }
  }
  maskKnown[slot] = 1;
  maskCache[slot] = m;
  return maskCache[slot];
}

int widthOf(int i, const Pos& p) { return p.o ? pieces[i].h : pieces[i].w; }
int heightOf(int i, const Pos& p) { return p.o ? pieces[i].w : pieces[i].h; }

bool inTray(int i, const Pos& p) {
  return p.x >= 0 && p.y >= 0 && p.x + widthOf(i, p) <= W && p.y + heightOf(i, p) <= H;
}

/// Is piece k of the packing, moved by (dx, dy), off the tray or in another piece?
bool blocked(const std::vector<Pos>& s, std::size_t k, int dx, int dy) {
  const Pos moved{s[k].o, s[k].x + dx, s[k].y + dy};
  if (!inTray(static_cast<int>(k), moved)) return true;
  const Mask& m = maskOf(static_cast<int>(k), moved);
  for (std::size_t j = 0; j < s.size(); ++j) {
    if (j != k && meets(m, maskOf(static_cast<int>(j), s[j]))) return true;
  }
  return false;
}

std::uint64_t keyOf(const std::vector<Pos>& s) {
  std::uint64_t key = 0;
  for (const Pos& p : s) key = key << 10 | static_cast<std::uint64_t>(p.o << 9 | p.x << 5 | p.y);  // x < 16, y < 32
  return key;
}

/// Copies of a size given their places in (y, x) order.
void orderCopies(std::vector<Pos>& s) {
  for (bool swapped = true; swapped;) {  // a bubble sort along each chain of copies
    swapped = false;
    for (std::size_t k = 1; k < s.size(); ++k) {
      if (pieces[k].prevCopy < 0) continue;
      Pos& hi = s[k];
      Pos& lo = s[pieces[k].prevCopy];
      if (std::pair(hi.y, hi.x) < std::pair(lo.y, lo.x)) {
        std::swap(hi, lo);
        swapped = true;
      }
    }
  }
}

std::vector<std::vector<Pos>> all;

void enumerate(std::vector<Pos>& chosen, const Mask& full) {
  const int i = static_cast<int>(chosen.size());
  if (i == static_cast<int>(pieces.size())) {
    all.push_back(chosen);
    return;
  }
  for (int o = 0; o < (turn && pieces[i].w != pieces[i].h ? 2 : 1); ++o) {
    for (int y = 0; y + heightOf(i, {o, 0, 0}) <= H; ++y) {
      for (int x = 0; x + widthOf(i, {o, 0, 0}) <= W; ++x) {
        const Pos p{o, x, y};
        const int prev = pieces[i].prevCopy;
        if (prev >= 0 && std::pair(y, x) < std::pair(chosen[prev].y, chosen[prev].x)) continue;
        const Mask& m = maskOf(i, p);
        if (meets(m, full)) continue;
        Mask next = full;
        add(next, m);
        chosen.push_back(p);
        enumerate(chosen, next);
        chosen.pop_back();
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 7 || (argc - 4) % 3) {
    std::fprintf(stderr, "usage: tray_brute W H TURN w1 h1 b1 ...\n");
    return 2;
  }
  W = std::atoi(argv[1]);
  H = std::atoi(argv[2]);
  turn = std::atoi(argv[3]) != 0;
  for (int k = 4; k + 2 < argc; k += 3) {
    Piece p{std::atoi(argv[k]), std::atoi(argv[k + 1]), std::atoi(argv[k + 2])};
    for (int j = static_cast<int>(pieces.size()) - 1; j >= 0 && p.prevCopy < 0; --j) {
      const Piece& q = pieces[j];
      if (q.b != p.b) continue;
      if (q.w == p.w && q.h == p.h) {
        p.prevCopy = j;
      } else if (turn && q.w == p.h && q.h == p.w) {
        // A copy given turned: kept the way the first is, so that two copies'
        // places can be swapped.
        p.prevCopy = j;
        std::swap(p.w, p.h);
      }
    }
    pieces.push_back(p);
  }
  if (W > 15 || H > 31 || W * H * 4 > kWords * 64 || pieces.size() > 6) {
    std::fprintf(stderr, "tray_brute: too large (tray up to 15 wide, 256 squares, 6 pieces)\n");
    return 2;
  }
  maskCache.resize(pieces.size() * 2 * W * H);
  maskKnown.assign(maskCache.size(), 0);

  std::vector<Pos> chosen;
  enumerate(chosen, Mask{});

  std::vector<char> settled(all.size()), pinned(all.size());
  long long settledCount = 0, pinnedCount = 0;
  for (std::size_t s = 0; s < all.size(); ++s) {
    bool isSettled = true, isPinned = true;
    for (std::size_t k = 0; k < pieces.size(); ++k) {
      if (!blocked(all[s], k, 0, -1) || !blocked(all[s], k, -1, 0)) isSettled = false;
      if (!blocked(all[s], k, 1, 0) && !blocked(all[s], k, 1, -1)) isPinned = false;
    }
    settled[s] = isSettled;
    pinned[s] = isSettled && isPinned;
    settledCount += settled[s];
    pinnedCount += pinned[s];
  }

  // The lattice's arrangements: packings joined by one piece moving one step.
  long long components = -1, withoutSettled = -1, withoutPinned = -1;
  if (all.size() <= 3000000) {
    std::unordered_map<std::uint64_t, std::size_t> index;
    index.reserve(all.size() * 2);
    for (std::size_t s = 0; s < all.size(); ++s) index[keyOf(all[s])] = s;
    std::vector<std::size_t> parent(all.size());
    for (std::size_t s = 0; s < all.size(); ++s) parent[s] = s;
    const auto find = [&](std::size_t a) {
      while (parent[a] != a) a = parent[a] = parent[parent[a]];
      return a;
    };
    for (std::size_t s = 0; s < all.size(); ++s) {
      for (std::size_t k = 0; k < pieces.size(); ++k) {
        for (const auto& [dx, dy] : {std::pair(0, -1), std::pair(-1, 0)}) {  // up and right are these, reversed
          if (blocked(all[s], k, dx, dy)) continue;
          std::vector<Pos> next = all[s];
          next[k].x += dx;
          next[k].y += dy;
          orderCopies(next);
          parent[find(index.at(keyOf(next)))] = find(s);
        }
      }
    }
    std::vector<char> hasSettled(all.size()), hasPinned(all.size());
    for (std::size_t s = 0; s < all.size(); ++s) {
      if (settled[s]) hasSettled[find(s)] = 1;
      if (pinned[s]) hasPinned[find(s)] = 1;
    }
    components = withoutSettled = withoutPinned = 0;
    for (std::size_t s = 0; s < all.size(); ++s) {
      if (find(s) != s) continue;
      ++components;
      withoutSettled += !hasSettled[s];
      withoutPinned += !hasPinned[s];
    }
  }

  std::printf("lattice %zu\nsettled %lld\npinned %lld\n", all.size(), settledCount, pinnedCount);
  std::printf("components %lld\ncomponents_without_settled %lld\ncomponents_without_pinned %lld\n", components,
              withoutSettled, withoutPinned);
  for (std::size_t s = 0; s < all.size(); ++s) {
    if (!settled[s]) continue;
    for (int pass = 0; pass < (pinned[s] ? 2 : 1); ++pass) {
      std::printf(pass ? "P" : "S");
      for (std::size_t k = 0; k < pieces.size(); ++k) {
        std::printf(" %d %d %d %d", all[s][k].x, all[s][k].y, widthOf(static_cast<int>(k), all[s][k]),
                    heightOf(static_cast<int>(k), all[s][k]));
      }
      std::printf("\n");
    }
  }
  return 0;
}
