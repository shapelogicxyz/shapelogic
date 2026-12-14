// SPDX-License-Identifier: GPL-3.0-or-later
//
// box_brute: the slow, sure answer that box_lab is checked against
// (check_box.py). Every piece at every lattice position in every way it can
// lie, on a bitmask of unit cells; the settled packings (no piece can move a
// step down, back or left) are printed. Boxes of up to 128 cells.
//
// Usage: box_brute W D H TURN a1 b1 c1 a2 b2 c2 ...   (lattice steps)
// Prints "settled N" and a line "S x y z w d h ..." for each, the pieces in
// the given order. Copies of a size are told apart by (z, y, x) only.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using Mask = unsigned __int128;

struct Dims {
  int w, d, h;
  bool operator==(const Dims&) const = default;
};
struct Pos {
  Dims t;
  int x, y, z;
};

int W, D, H;
std::vector<std::vector<Dims>> ways;
std::vector<int> prevCopy;
Mask maskOf(const Pos& p);
std::vector<std::vector<Pos>> settledPackings;  // only these are kept: the lattice packings are too many
long long latticeCount;

/// Can no piece of the packing move a step down, back or left?
bool isSettled(const std::vector<Pos>& s, Mask full) {
  for (const Pos& p : s) {
    const Mask others = full & ~maskOf(p);
    for (const auto& [dx, dy, dz] : {std::array{-1, 0, 0}, std::array{0, -1, 0}, std::array{0, 0, -1}}) {
      const Pos moved{p.t, p.x + dx, p.y + dy, p.z + dz};
      if (moved.x >= 0 && moved.y >= 0 && moved.z >= 0 && !(maskOf(moved) & others)) return false;
    }
  }
  return true;
}

Mask maskOf(const Pos& p) {
  Mask m = 0;
  for (int z = p.z; z < p.z + p.t.h; ++z) {
    for (int y = p.y; y < p.y + p.t.d; ++y) {
      for (int x = p.x; x < p.x + p.t.w; ++x) m |= Mask{1} << ((z * D + y) * W + x);
    }
  }
  return m;
}

void enumerate(std::vector<Pos>& chosen, Mask full) {
  const std::size_t i = chosen.size();
  if (i == ways.size()) {
    ++latticeCount;
    if (isSettled(chosen, full)) settledPackings.push_back(chosen);
    return;
  }
  for (const Dims& t : ways[i]) {
    for (int z = 0; z + t.h <= H; ++z) {
      for (int y = 0; y + t.d <= D; ++y) {
        for (int x = 0; x + t.w <= W; ++x) {
          const Pos p{t, x, y, z};
          if (prevCopy[i] >= 0) {
            const Pos& q = chosen[prevCopy[i]];
            if (std::array{z, y, x} < std::array{q.z, q.y, q.x}) continue;
          }
          const Mask m = maskOf(p);
          if (m & full) continue;
          chosen.push_back(p);
          enumerate(chosen, full | m);
          chosen.pop_back();
        }
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 8 || (argc - 5) % 3) {
    std::fprintf(stderr, "usage: box_brute W D H TURN a1 b1 c1 ...\n");
    return 2;
  }
  W = std::atoi(argv[1]);
  D = std::atoi(argv[2]);
  H = std::atoi(argv[3]);
  const bool turn = std::atoi(argv[4]) != 0;
  if (W * D * H > 128) {
    std::fprintf(stderr, "box_brute: more than 128 cells\n");
    return 2;
  }
  std::vector<std::array<int, 3>> keys;
  for (int k = 5; k + 2 < argc; k += 3) {
    std::array<int, 3> s = {std::atoi(argv[k]), std::atoi(argv[k + 1]), std::atoi(argv[k + 2])};
    if (turn) std::sort(s.begin(), s.end());
    std::vector<Dims> w = {{s[0], s[1], s[2]}};
    if (turn) {
      for (const Dims& t : {Dims{s[0], s[2], s[1]}, Dims{s[1], s[0], s[2]}, Dims{s[1], s[2], s[0]},
                            Dims{s[2], s[0], s[1]}, Dims{s[2], s[1], s[0]}}) {
        if (std::find(w.begin(), w.end(), t) == w.end()) w.push_back(t);
      }
    }
    int prev = -1;
    for (int j = static_cast<int>(keys.size()) - 1; j >= 0 && prev < 0; --j) {
      if (keys[j] == s) prev = j;
    }
    ways.push_back(w);
    prevCopy.push_back(prev);
    keys.push_back(s);
  }
  std::vector<Pos> chosen;
  enumerate(chosen, 0);

  std::printf("lattice %lld\nsettled %zu\n", latticeCount, settledPackings.size());
  for (const auto& packing : settledPackings) {
    std::printf("S");
    for (const Pos& p : packing) std::printf(" %d %d %d %d %d %d", p.x, p.y, p.z, p.t.w, p.t.d, p.t.h);
    std::printf("\n");
  }
  return 0;
}
