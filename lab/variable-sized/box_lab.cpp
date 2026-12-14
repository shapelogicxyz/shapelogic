// SPDX-License-Identifier: GPL-3.0-or-later
//
// box_lab: tray_lab's search carried to three dimensions, as an experiment.
// Plain boxes (no bevels) of sizes in millimeters in a box, square-on. Not
// part of the application; one file, made to be changed.
//
// The same ideas as tray_lab.cpp, one dimension more:
//   - a packing is settled when no piece can move a step down (-z), back (-y)
//     or left (-x); every arrangement has one;
//   - pieces are placed in order of (z, y, x) of their lowest corner, so what
//     holds a piece up is placed before it and (x, y) decide z;
//   - a left edge is a sum of the widths of a chain of pieces to the wall, and
//     a back edge a sum of depths, so no position is tried step by step;
//   - what holds a piece from the left or the back may come later, and a
//     branch is dead once later pieces start above such a piece's top;
//   - the bare volume under the height reached stays bare.
//
// Usage: box_lab PUZZLE.txt [--no-turn] [--step MM] [--limit N] [--time-limit S]
//                [--print] [--json] [--no-groups]
// The file: lines "Name - X - Y - Z" in millimeters; the line named Box is
// the box.
#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using i64 = long long;
using Clock = std::chrono::steady_clock;

struct Dims {
  int w, d, h;  // along x, y, z
  bool operator==(const Dims&) const = default;
};

struct Placed {
  int x, y, z, w, d, h, i;
};
using Packing = std::vector<Placed>;  // by piece index

[[noreturn]] void fail(const std::string& why) {
  std::fprintf(stderr, "box_lab: %s\n", why.c_str());
  std::exit(2);
}

// ---------------------------------------------------------------- the input

int W, D, H, n;
double stepMm = 0;  // 0: the largest step that divides every length
bool turn = true;
std::vector<std::string> names;
std::vector<std::vector<Dims>> turns;  // the ways each piece may lie
std::vector<int> minSide, prevCopy;
std::vector<int> xs, ys;               // every left edge, every back edge
i64 slack;

void readPuzzle(const std::string& path) {
  std::ifstream in(path);
  if (!in) fail("cannot read " + path);
  std::vector<std::array<i64, 3>> rows;  // micrometers
  std::array<i64, 3> box{};
  bool haveBox = false;
  std::string line;
  while (std::getline(in, line)) {
    std::vector<std::string> parts;
    for (std::size_t at = 0;;) {
      const std::size_t cut = line.find(" - ", at);
      parts.push_back(line.substr(at, cut == std::string::npos ? cut : cut - at));
      if (cut == std::string::npos) break;
      at = cut + 3;
    }
    if (parts.size() < 4) continue;
    char* end = nullptr;
    const double x = std::strtod(parts[1].c_str(), &end);
    if (end == parts[1].c_str()) continue;  // the header line
    const std::array<i64, 3> v = {std::llround(x * 1000), std::llround(std::stod(parts[2]) * 1000),
                                  std::llround(std::stod(parts[3]) * 1000)};
    if (parts[0] == "Box" || parts[0] == "box") {
      box = v;
      haveBox = true;
    } else {
      names.push_back(parts[0]);
      rows.push_back(v);
    }
  }
  if (!haveBox || rows.empty()) fail("the file needs a Box line and pieces");
  if (rows.size() > 32) fail("more than 32 pieces");
  i64 stepUm = std::llround(stepMm * 1000);
  for (const i64 s : {10000, 5000, 2000, 1000, 500, 100, 50, 20, 10, 5, 2, 1}) {
    if (stepUm > 0) break;
    bool all = box[0] % s == 0 && box[1] % s == 0 && box[2] % s == 0;
    for (const auto& r : rows) all = all && r[0] % s == 0 && r[1] % s == 0 && r[2] % s == 0;
    if (all) {
      stepUm = s;
      break;
    }
  }
  for (const auto& r : rows) {
    if (r[0] % stepUm || r[1] % stepUm || r[2] % stepUm) fail("a length is not a whole number of steps");
  }
  stepMm = static_cast<double>(stepUm) / 1000.0;
  W = static_cast<int>(box[0] / stepUm);
  D = static_cast<int>(box[1] / stepUm);
  H = static_cast<int>(box[2] / stepUm);
  n = static_cast<int>(rows.size());
  slack = static_cast<i64>(W) * D * H;
  std::vector<std::array<int, 3>> sorted;
  for (int i = 0; i < n; ++i) {
    const int a = static_cast<int>(rows[i][0] / stepUm), b = static_cast<int>(rows[i][1] / stepUm),
              c = static_cast<int>(rows[i][2] / stepUm);
    if (a <= 0 || b <= 0 || c <= 0) fail("a piece has no size: " + names[i]);
    slack -= static_cast<i64>(a) * b * c;
    std::vector<Dims> ways = {{a, b, c}};
    if (turn) {
      for (const Dims& t : {Dims{a, c, b}, Dims{b, a, c}, Dims{b, c, a}, Dims{c, a, b}, Dims{c, b, a}}) {
        if (std::find(ways.begin(), ways.end(), t) == ways.end()) ways.push_back(t);
      }
    }
    turns.push_back(ways);
    minSide.push_back(turn ? std::min({a, b, c}) : c);
    std::array<int, 3> key = {a, b, c};
    if (turn) std::sort(key.begin(), key.end());
    prevCopy.push_back(-1);
    for (int k = i - 1; k >= 0 && prevCopy[i] < 0; --k) {
      if (sorted[k] == key) prevCopy[i] = k;
    }
    sorted.push_back(key);
  }
  // Where an edge can be: the extents of a chain of pieces from the wall.
  const auto edges = [&](int size, bool alongX) {
    int least = INT_MAX;
    for (const auto& ways : turns) {
      for (const Dims& t : ways) least = std::min(least, alongX ? t.w : t.d);
    }
    std::set<int> sums = {0};
    for (const auto& ways : turns) {
      std::set<int> next = sums;
      for (const int s : sums) {
        for (const Dims& t : ways) {
          const int e = s + (alongX ? t.w : t.d);
          if (e <= size - least) next.insert(e);
        }
      }
      sums = std::move(next);
    }
    return std::vector<int>(sums.begin(), sums.end());
  };
  xs = edges(W, true);
  ys = edges(D, false);
}

// -------------------------------------------------------------- the search

i64 nodes, tried, packingsFound, limitCount;
i64 cutCeiling, cutUnheldAtEnd, cutWaste, cutOffBox, cutOrder, cutAboveCeiling;
bool timedOut;
bool hasDeadline;
Clock::time_point deadline;
std::vector<Placed> placed;
std::vector<Packing> packings;

bool overlap(int x, int y, int z, int w, int d, int h, const Placed& q) {
  return x < q.x + q.w && q.x < x + w && y < q.y + q.d && q.y < y + d && z < q.z + q.h && q.z < z + h;
}

/// Is the piece, moved by (dx, dy, dz), out of the box or in another of `all`?
bool blockedAt(const std::vector<Placed>& all, const Placed& a, int dx, int dy, int dz) {
  const int x = a.x + dx, y = a.y + dy, z = a.z + dz;
  if (x < 0 || y < 0 || z < 0 || x + a.w > W || y + a.d > D || z + a.h > H) return true;
  for (const Placed& q : all) {
    if (q.i != a.i && overlap(x, y, z, a.w, a.d, a.h, q)) return true;
  }
  return false;
}

/// The volume of the placed pieces inside a box.
i64 covered(int x0, int y0, int z0, int x1, int y1, int z1) {
  i64 v = 0;
  for (const Placed& p : placed) {
    const int ox = std::min(x1, p.x + p.w) - std::max(x0, p.x);
    const int oy = std::min(y1, p.y + p.d) - std::max(y0, p.y);
    const int oz = std::min(z1, p.z + p.h) - std::max(z0, p.z);
    if (ox > 0 && oy > 0 && oz > 0) v += static_cast<i64>(ox) * oy * oz;
  }
  return v;
}

void step(unsigned used, int lastZ, int lastY, int lastX) {
  if (timedOut || (limitCount && packingsFound >= limitCount)) return;
  ++nodes;
  if ((nodes & 0xFFF) == 0 && hasDeadline && Clock::now() >= deadline) {
    timedOut = true;
    return;
  }
  // A piece nothing holds from the left or the back needs a later piece
  // beside it, and every later piece starts at or above the height reached.
  int ceiling = H + 1;
  for (const Placed& a : placed) {
    if (!blockedAt(placed, a, -1, 0, 0) || !blockedAt(placed, a, 0, -1, 0)) ceiling = std::min(ceiling, a.z + a.h);
  }
  if (static_cast<int>(placed.size()) == n) {
    if (ceiling <= H) {
      ++cutUnheldAtEnd;
      return;
    }
    ++packingsFound;
    Packing p = placed;
    std::sort(p.begin(), p.end(), [](const Placed& a, const Placed& b) { return a.i < b.i; });
    packings.push_back(std::move(p));
    return;
  }
  if (ceiling <= lastZ) {
    ++cutCeiling;
    return;
  }
  int low = INT_MAX;
  for (int i = 0; i < n; ++i) {
    if (!(used & (1u << i))) low = std::min(low, minSide[i]);
  }
  // A later piece starts at (z, y' >= y) or at zNext(z) or above: what is bare
  // under z, and in the layer from z to zNext(z) behind y, stays bare.
  const auto waste = [&](int z, int y) {
    int zn = z + low;
    for (const Placed& p : placed) {
      if (p.z + p.h > z) zn = std::min(zn, p.z + p.h);
    }
    return static_cast<i64>(W) * D * z - covered(0, 0, 0, W, D, z) + static_cast<i64>(W) * y * (zn - z) -
           covered(0, 0, z, W, y, zn);
  };
  if (waste(lastZ, lastY) > slack) {
    ++cutWaste;
    return;
  }

  for (int i = 0; i < n; ++i) {
    if (used & (1u << i)) continue;
    if (prevCopy[i] >= 0 && !(used & (1u << prevCopy[i]))) continue;  // copies in one order only
    for (const Dims& t : turns[i]) {
      if (t.h > H) continue;
      for (const int y : ys) {
        if (y + t.d > D) break;
        for (const int x : xs) {
          if (x + t.w > W) break;
          ++tried;
          // What holds the piece up is placed already, so (x, y) decide z.
          int z = 0;
          for (const Placed& c : placed) {
            if (x < c.x + c.w && c.x < x + t.w && y < c.y + c.d && c.y < y + t.d) z = std::max(z, c.z + c.h);
          }
          if (z + t.h > H) {
            ++cutOffBox;
            continue;
          }
          if (z >= ceiling) {
            ++cutAboveCeiling;
            continue;
          }
          if (std::array{z, y, x} <= std::array{lastZ, lastY, lastX}) {
            ++cutOrder;
            continue;
          }
          if (waste(z, y) > slack) {
            ++cutWaste;
            continue;
          }
          placed.push_back({x, y, z, t.w, t.d, t.h, i});
          step(used | (1u << i), z, y, x);
          placed.pop_back();
        }
      }
    }
  }
}

// ------------------------------------------------------------ arrangements

/// Pushes every piece down, back and left a step at a time until nothing moves.
void settle(Packing& p) {
  for (bool moved = true; moved;) {
    moved = false;
    for (Placed& a : p) {
      while (!blockedAt(p, a, 0, 0, -1)) --a.z, moved = true;
      while (!blockedAt(p, a, 0, -1, 0)) --a.y, moved = true;
      while (!blockedAt(p, a, -1, 0, 0)) --a.x, moved = true;
    }
  }
}

void orderCopies(Packing& p) {
  for (bool swapped = true; swapped;) {
    swapped = false;
    for (int k = 1; k < n; ++k) {
      if (prevCopy[k] < 0) continue;
      Placed& hi = p[k];
      Placed& lo = p[prevCopy[k]];
      if (std::array{hi.z, hi.y, hi.x} < std::array{lo.z, lo.y, lo.x}) {
        std::swap(hi, lo);
        std::swap(hi.i, lo.i);
        swapped = true;
      }
    }
  }
}

std::vector<int> keyOf(const Packing& p) {
  std::vector<int> key;
  for (const Placed& a : p) key.insert(key.end(), {a.x, a.y, a.z, a.w, a.d, a.h});
  return key;
}

struct Groups {
  i64 byMoves = 0, arrangements = 0, imagesNotFound = 0;
};

Groups groupPackings() {
  Groups g;
  const std::size_t count = packings.size();
  std::vector<std::size_t> parent(count);
  for (std::size_t k = 0; k < count; ++k) parent[k] = k;
  const auto find = [&](std::size_t a) {
    while (parent[a] != a) a = parent[a] = parent[parent[a]];
    return a;
  };
  const auto groupCount = [&] {
    i64 c = 0;
    for (std::size_t k = 0; k < count; ++k) c += find(k) == k;
    return c;
  };
  // The same arrangement, the pieces moved without lifting: every pair is kept
  // apart by a face (of six) that both packings share.
  const auto apart = [](const Placed& a, const Placed& b) {
    return static_cast<unsigned>(b.x >= a.x + a.w) | static_cast<unsigned>(a.x >= b.x + b.w) << 1 |
           static_cast<unsigned>(b.y >= a.y + a.d) << 2 | static_cast<unsigned>(a.y >= b.y + b.d) << 3 |
           static_cast<unsigned>(b.z >= a.z + a.h) << 4 | static_cast<unsigned>(a.z >= b.z + b.h) << 5;
  };
  std::map<std::vector<int>, std::vector<std::size_t>> byTurns;
  std::vector<std::vector<unsigned char>> masks(count);
  for (std::size_t k = 0; k < count; ++k) {
    std::vector<int> lie;
    for (const Placed& a : packings[k]) lie.insert(lie.end(), {a.w, a.d});
    byTurns[lie].push_back(k);
    for (int i = 0; i < n; ++i) {
      for (int j = i + 1; j < n; ++j) masks[k].push_back(static_cast<unsigned char>(apart(packings[k][i], packings[k][j])));
    }
  }
  for (const auto& [lie, members] : byTurns) {
    for (std::size_t a = 0; a < members.size(); ++a) {
      for (std::size_t b = a + 1; b < members.size(); ++b) {
        bool same = true;
        for (std::size_t k = 0; k < masks[members[a]].size() && same; ++k) {
          same = (masks[members[a]][k] & masks[members[b]][k]) != 0;
        }
        if (same) parent[find(members[a])] = find(members[b]);
      }
    }
  }
  g.byMoves = groupCount();

  // The box turned or mirrored (the ways that keep its three sizes), the
  // pieces settled again.
  std::map<std::vector<int>, std::size_t> index;
  for (std::size_t k = 0; k < count; ++k) index[keyOf(packings[k])] = k;
  const std::array<int, 3> size = {W, D, H};
  std::array<int, 3> perm = {0, 1, 2};
  do {
    if (size[perm[0]] != W || size[perm[1]] != D || size[perm[2]] != H) continue;
    if (!turn && perm != std::array{0, 1, 2}) continue;  // would turn the pieces
    for (int flips = 0; flips < 8; ++flips) {
      if (flips == 0 && perm == std::array{0, 1, 2}) continue;
      for (std::size_t k = 0; k < count; ++k) {
        Packing p = packings[k];
        for (Placed& a : p) {
          std::array<int, 3> at = {a.x, a.y, a.z}, ext = {a.w, a.d, a.h};
          for (int axis = 0; axis < 3; ++axis) {
            if (flips & (1 << axis)) at[axis] = size[axis] - at[axis] - ext[axis];
          }
          a.x = at[perm[0]], a.y = at[perm[1]], a.z = at[perm[2]];
          a.w = ext[perm[0]], a.d = ext[perm[1]], a.h = ext[perm[2]];
        }
        settle(p);
        orderCopies(p);
        const auto hit = index.find(keyOf(p));
        if (hit == index.end()) {
          ++g.imagesNotFound;
        } else {
          parent[find(hit->second)] = find(k);
        }
      }
    }
  } while (std::next_permutation(perm.begin(), perm.end()));
  g.arrangements = groupCount();
  return g;
}

}  // namespace

int main(int argc, char** argv) {
  std::string file;
  double timeLimit = 0;
  bool print = false, json = false, groups = true;
  for (int k = 1; k < argc; ++k) {
    const std::string a = argv[k];
    if (a == "--no-turn") {
      turn = false;
    } else if (a == "--step" && k + 1 < argc) {
      stepMm = std::atof(argv[++k]);
    } else if (a == "--limit" && k + 1 < argc) {
      limitCount = std::atoll(argv[++k]);
    } else if (a == "--time-limit" && k + 1 < argc) {
      timeLimit = std::atof(argv[++k]);
    } else if (a == "--print") {
      print = true;
    } else if (a == "--json") {
      json = true;
    } else if (a == "--no-groups") {
      groups = false;
    } else if (!a.empty() && a[0] == '-') {
      fail("unknown option " + a + " (the usage is at the top of box_lab.cpp)");
    } else {
      file = a;
    }
  }
  if (file.empty()) fail("no puzzle file");
  readPuzzle(file);

  const auto start = Clock::now();
  if (timeLimit > 0) {
    hasDeadline = true;
    deadline = start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(timeLimit));
  }
  if (slack >= 0) step(0, 0, 0, -1);
  const double wall = std::chrono::duration<double>(Clock::now() - start).count();
  const char* status = timedOut ? "time limit" : (limitCount && packingsFound >= limitCount) ? "limit" : "finished";
  const bool grouped = groups && packings.size() <= 20000;
  const Groups g = grouped ? groupPackings() : Groups{};

  if (print) {
    for (const Packing& p : packings) {
      std::printf("packing");
      for (const Placed& a : p) std::printf(" %d %d %d %d %d %d", a.x, a.y, a.z, a.w, a.d, a.h);
      std::printf("\n");
    }
  }
  const double spare = static_cast<double>(slack) * stepMm * stepMm * stepMm;
  const double sparePart = 100.0 * static_cast<double>(slack) / (static_cast<double>(W) * D * H);
  if (json) {
    std::printf(
        "{\"file\":\"%s\",\"step_mm\":%g,\"box_steps\":[%d,%d,%d],\"pieces\":%d,\"turn\":%s,\"spare_mm3\":%.3f,"
        "\"spare_percent\":%.3f,\"left_edges\":%zu,\"back_edges\":%zu,\"status\":\"%s\",\"packings\":%lld,"
        "\"grouped\":%s,\"by_moves\":%lld,\"arrangements\":%lld,\"images_not_found\":%lld,\"wall_s\":%.4f,"
        "\"nodes\":%lld,\"tried\":%lld,\"cut_ceiling\":%lld,\"cut_unheld_at_end\":%lld,\"cut_waste\":%lld,"
        "\"cut_off_box\":%lld,\"cut_above_ceiling\":%lld,\"cut_order\":%lld}\n",
        file.c_str(), stepMm, W, D, H, n, turn ? "true" : "false", spare, sparePart, xs.size(), ys.size(), status,
        packingsFound, grouped ? "true" : "false", g.byMoves, g.arrangements, g.imagesNotFound, wall, nodes, tried,
        cutCeiling, cutUnheldAtEnd, cutWaste, cutOffBox, cutAboveCeiling, cutOrder);
    return 0;
  }
  std::printf("puzzle            %s\n", file.c_str());
  std::printf("box               %g x %g x %g mm (%d x %d x %d steps of %g mm)\n", W * stepMm, D * stepMm, H * stepMm, W,
              D, H, stepMm);
  std::printf("pieces            %d, turning %s\n", n, turn ? "on" : "off");
  std::printf("spare volume      %.2f mm3 (%.2f %% of the box)\n", spare, sparePart);
  std::printf("edges             %zu left and %zu back candidates of %d and %d lattice positions\n", xs.size(),
              ys.size(), W + 1, D + 1);
  std::printf("\nstatus            %s\n", status);
  std::printf("packings          %lld\n", packingsFound);
  if (grouped) {
    std::printf("arrangements      %lld (by moves alone %lld; images not found %lld)\n", g.arrangements, g.byMoves,
                g.imagesNotFound);
  } else {
    std::printf("arrangements      not grouped\n");
  }
  std::printf("wall time         %.3f s\n", wall);
  std::printf("nodes             %lld\n", nodes);
  std::printf("tried             %lld (left edge, back edge, piece, turn)\n", tried);
  std::printf("cut: off box      %lld\n", cutOffBox);
  std::printf("cut: order        %lld\n", cutOrder);
  std::printf("cut: above ceil.  %lld\n", cutAboveCeiling);
  std::printf("cut: waste        %lld\n", cutWaste);
  std::printf("dead: ceiling     %lld nodes\n", cutCeiling);
  std::printf("dead: unheld end  %lld full packings\n", cutUnheldAtEnd);
  return 0;
}
