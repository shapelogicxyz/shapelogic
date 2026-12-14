// SPDX-License-Identifier: GPL-3.0-or-later
//
// tray_lab: an experiment bench for docs/PLAN_REVIEW/VARIABLE-2D-PLAN.md.
// Not part of the application: one file, no dependency on core/, made to be
// changed. It finds every settled way rectangles and octagons (rectangles with
// their four corners cut by a bevel) of sizes given in millimeters fit
// square-on in a rectangular tray, and says what the search cost.
//
// The search is the plan's ("The search"), first written as the prototype
// tmp/rect-tray/bevel_search.cpp: all lengths are whole lattice steps, a
// packing is settled when no piece can move one step down or one step left,
// and pieces are placed in order of (y, x) of their lower left corner.
//
// What can be switched, to measure it (see README.md):
//   --slide pinned    also refuse a piece that can still slide one step right
//                     and then one step down (a piece resting on a corner)
//   --threads N       the first --split-depth placements become tasks
//   --fix-transpose   square tray: one piece is never turned
//   --no-bound        the bare-area bound off
//
// Build: make. Usage: tray_lab PUZZLE.txt [options], tray_lab --help.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using i64 = long long;
using Clock = std::chrono::steady_clock;

constexpr int kMaxPieces = 32;

// ---------------------------------------------------------------- the input

struct Options {
  std::string file;
  double stepMm = 0;     // 0: the largest step that divides every length
  double bevelMm = -1;   // >= 0: this bevel for every piece
  double trayW = -1, trayH = -1;
  bool turn = true;
  bool pinned = false;
  std::string order = "auto";  // bottom, center, or auto: bottom where it is safe
  bool fixTranspose = false;
  bool bound = true;
  int threads = 1;
  int splitDepth = 2;
  i64 limit = 0;
  double timeLimit = 0;
  bool print = false;
  bool json = false;
  bool groups = true;
  std::string svg;       // a drawing of the first packing goes here
};

/// A piece or the tray as the file gives it, in micrometers.
struct Row {
  std::string name;
  i64 w = 0, h = 0, b = 0;
};

/// A piece in lattice steps.
struct Piece {
  std::string name;
  int w = 0, h = 0, b = 0;
};

struct Puzzle {
  i64 stepUm = 0;
  int W = 0, H = 0;
  std::vector<Piece> pieces;
};

[[noreturn]] void fail(const std::string& why) {
  std::fprintf(stderr, "tray_lab: %s\n", why.c_str());
  std::exit(2);
}

i64 toUm(double mm) { return std::llround(mm * 1000.0); }

std::string trim(std::string s) {
  const auto notSpace = [](unsigned char c) { return !std::isspace(c); };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
  s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
  return s;
}

/// Reads "Name - X - Y" or "Name - X - Y - Bevel" lines (millimeters). The
/// line whose name is Tray is the tray. Lines without numbers are skipped.
std::vector<Row> readTable(const std::string& path) {
  std::ifstream in(path);
  if (!in) fail("cannot read " + path);
  std::vector<Row> rows;
  std::string line;
  while (std::getline(in, line)) {
    std::vector<std::string> parts;
    std::size_t at = 0;
    for (;;) {
      const std::size_t cut = line.find(" - ", at);
      parts.push_back(trim(line.substr(at, cut == std::string::npos ? cut : cut - at)));
      if (cut == std::string::npos) break;
      at = cut + 3;
    }
    if (parts.size() < 3) continue;
    char* end = nullptr;
    const double x = std::strtod(parts[1].c_str(), &end);
    if (end == parts[1].c_str()) continue;  // the header line
    const double y = std::strtod(parts[2].c_str(), nullptr);
    const double b = parts.size() > 3 ? std::strtod(parts[3].c_str(), nullptr) : 0.0;
    rows.push_back({parts[0], toUm(x), toUm(y), toUm(b)});
  }
  return rows;
}

Puzzle readPuzzle(const Options& opt) {
  std::vector<Row> rows = readTable(opt.file);
  Row tray;
  bool haveTray = false;
  std::vector<Row> pieces;
  for (const Row& r : rows) {
    if (r.name == "Tray" || r.name == "tray") {
      tray = r;
      haveTray = true;
    } else {
      pieces.push_back(r);
    }
  }
  if (opt.trayW > 0) {
    tray.w = toUm(opt.trayW);
    tray.h = toUm(opt.trayH > 0 ? opt.trayH : opt.trayW);
    haveTray = true;
  }
  if (!haveTray) fail("no Tray line in the file and no --tray");
  if (pieces.empty()) fail("no pieces in the file");
  if (pieces.size() > kMaxPieces) fail("more than 32 pieces");
  if (opt.bevelMm >= 0) {
    for (Row& r : pieces) r.b = toUm(opt.bevelMm);
  }

  Puzzle pz;
  std::vector<i64> lengths = {tray.w, tray.h};
  for (const Row& r : pieces) lengths.insert(lengths.end(), {r.w, r.h, r.b});
  if (opt.stepMm > 0) {
    pz.stepUm = toUm(opt.stepMm);
  } else {
    for (const i64 s : {1000, 500, 100, 50, 20, 10, 5, 2, 1}) {
      if (std::all_of(lengths.begin(), lengths.end(), [s](i64 v) { return v % s == 0; })) {
        pz.stepUm = s;
        break;
      }
    }
  }
  if (pz.stepUm <= 0) fail("the step must be more than 0");
  for (const i64 v : lengths) {
    if (v % pz.stepUm) fail("a length is not a whole number of steps: " + std::to_string(v) + " um");
  }
  pz.W = static_cast<int>(tray.w / pz.stepUm);
  pz.H = static_cast<int>(tray.h / pz.stepUm);
  for (const Row& r : pieces) {
    pz.pieces.push_back({r.name, static_cast<int>(r.w / pz.stepUm), static_cast<int>(r.h / pz.stepUm),
                         static_cast<int>(r.b / pz.stepUm)});
  }
  return pz;
}

// ------------------------------------------------- what the search is given

/// The puzzle made ready for the search. Read-only once built, shared by the
/// threads.
struct Problem {
  int W = 0, H = 0, n = 0;
  std::vector<std::vector<std::pair<int, int>>> turns;  // the (w, h) each piece may take
  std::vector<int> bevel;
  std::vector<int> minSide;   // the least height a piece can have
  std::vector<int> maxSide;   // the most height a piece can have
  std::vector<int> minWidth;  // the least width a piece can have
  std::vector<int> prevCopy;  // the piece of the same size before this one, or -1
  std::vector<int> xs;        // every left edge a settled piece can have
  int give = 0;               // the most two passing corners give back: a + b - 1
  i64 slack = 0;              // the tray's area less the pieces'
  int fixedPiece = -1;        // the piece --fix-transpose never turns
  bool turn = true;           // pieces may be turned
  bool center = false;        // pieces are placed in order of their centers' heights
  bool pinned = false;
  bool bound = true;
};

Problem makeProblem(const Puzzle& pz, const Options& opt) {
  Problem p;
  p.W = pz.W;
  p.H = pz.H;
  p.n = static_cast<int>(pz.pieces.size());
  p.turn = opt.turn;
  p.pinned = opt.pinned;
  p.bound = opt.bound;

  int maxB = 0;
  for (const Piece& q : pz.pieces) maxB = std::max(maxB, q.b);
  p.give = maxB > 0 ? 2 * maxB - 1 : 0;
  p.slack = static_cast<i64>(p.W) * p.H;
  for (int i = 0; i < p.n; ++i) {
    const Piece& q = pz.pieces[i];
    if (q.w <= 0 || q.h <= 0 || q.b < 0) fail("a piece has no size: " + q.name);
    if (q.w < 2 * q.b || q.h < 2 * q.b) fail("a bevel is more than half a side: " + q.name);
    p.bevel.push_back(q.b);
    p.slack -= static_cast<i64>(q.w) * q.h - 2LL * q.b * q.b;  // less four corner triangles
    p.prevCopy.push_back(-1);
    for (int k = i - 1; k >= 0; --k) {
      const Piece& o = pz.pieces[k];
      const bool same = o.b == q.b && ((o.w == q.w && o.h == q.h) || (opt.turn && o.w == q.h && o.h == q.w));
      if (same) {
        p.prevCopy[i] = k;
        break;
      }
    }
  }

  // A square tray mirrored across its diagonal turns every piece and keeps a
  // settled packing settled, so one piece of a size no other has may stay
  // unturned: every arrangement or its mirror image is still found.
  if (opt.fixTranspose && opt.turn && p.W == p.H) {
    for (int i = 0; i < p.n && p.fixedPiece < 0; ++i) {
      const Piece& q = pz.pieces[i];
      bool alone = q.w != q.h && p.prevCopy[i] < 0;
      for (int k = i + 1; k < p.n && alone; ++k) alone = p.prevCopy[k] != i;
      if (alone) p.fixedPiece = i;
    }
  }

  int lowW = INT_MAX;
  for (int i = 0; i < p.n; ++i) {
    const Piece& q = pz.pieces[i];
    p.turns.push_back({{q.w, q.h}});
    const bool turned = opt.turn && q.w != q.h && i != p.fixedPiece;
    if (turned) p.turns.back().push_back({q.h, q.w});
    p.minSide.push_back(turned ? std::min(q.w, q.h) : q.h);
    p.maxSide.push_back(turned ? std::max(q.w, q.h) : q.h);
    p.minWidth.push_back(turned ? std::min(q.w, q.h) : q.w);
    lowW = std::min(lowW, p.minWidth.back());
  }

  // In order of lower left corners, "what holds a piece up was placed before
  // it" needs every height to be at least the sum of two bevels that can
  // meet: a piece can rest on the corner of a much smaller one that starts
  // above its own bottom. In order of the centers' heights it always holds
  // (a bevel is at most half a side), at the price of a weaker bound.
  bool bottomSafe = true;
  for (int i = 0; i < p.n; ++i) bottomSafe = bottomSafe && p.minSide[i] >= p.bevel[i] + maxB;
  if (opt.order == "bottom" && !bottomSafe) {
    fail("--order bottom needs every height to be at least its bevel plus the largest bevel; use --order center");
  }
  p.center = opt.order == "center" || (opt.order == "auto" && !bottomSafe);

  // Where a left edge can be: the widths of the pieces in a chain to its left,
  // each contact giving back up to `give` steps where two corners pass.
  std::set<std::pair<int, int>> sums = {{0, 0}};
  for (int i = 0; i < p.n; ++i) {
    std::set<std::pair<int, int>> next = sums;
    for (const auto& [s, k] : sums) {
      for (const auto& [w, h] : p.turns[i]) {
        if (s + w - (k + 1) * p.give <= p.W - lowW) next.insert({s + w, k + 1});
      }
    }
    sums = std::move(next);
  }
  std::set<int> xset;
  for (const auto& [s, k] : sums) {
    for (int m = 0; m <= k * p.give; ++m) {
      if (s - m >= 0 && s - m <= p.W - lowW) xset.insert(s - m);
    }
  }
  p.xs.assign(xset.begin(), xset.end());
  return p;
}

// ------------------------------------------------------------- the metrics

/// What a search did. Every counter is a sum over the threads.
struct Metrics {
  i64 nodes = 0;          // partial packings reached (calls of step)
  i64 tried = 0;          // (left edge, piece, turn) combinations looked at
  i64 placed = 0;         // of those, the placements made
  i64 packings = 0;       // settled packings found
  i64 cutCeiling = 0;     // node dead: a piece nothing holds can no longer be held
  i64 cutUnheldAtEnd = 0; // every piece placed, one not held
  i64 cutWasteRow = 0;    // the rest of the left edges dropped: too much bare area
  i64 cutWaste = 0;       // one placement dropped: too much bare area
  i64 cutOffTray = 0;     // the piece would pass the right wall or the top
  i64 cutAboveCeiling = 0;// the piece would start above a piece it must hold
  i64 cutOrder = 0;       // the piece would come before the last one in (y, x) order
  i64 cutNoHolderRoom = 0;// pinned: no room at the right for what must stop its slide
  std::array<i64, kMaxPieces + 1> nodesAtDepth{};

  void add(const Metrics& o) {
    nodes += o.nodes;
    tried += o.tried;
    placed += o.placed;
    packings += o.packings;
    cutCeiling += o.cutCeiling;
    cutUnheldAtEnd += o.cutUnheldAtEnd;
    cutWasteRow += o.cutWasteRow;
    cutWaste += o.cutWaste;
    cutOffTray += o.cutOffTray;
    cutAboveCeiling += o.cutAboveCeiling;
    cutOrder += o.cutOrder;
    cutNoHolderRoom += o.cutNoHolderRoom;
    for (std::size_t d = 0; d < nodesAtDepth.size(); ++d) nodesAtDepth[d] += o.nodesAtDepth[d];
  }
};

// -------------------------------------------------------------- the search

struct Placed {
  int x, y, w, h, b, i;
};

/// A packing: every piece, in the order of the puzzle's pieces.
using Packing = std::vector<Placed>;

/// Do the octagon (ax, ay, aw, ah, bevel ab) and the placed piece overlap?
bool overlap(int ax, int ay, int aw, int ah, int ab, const Placed& q) {
  const int ox = std::min(q.x + q.w - ax, ax + aw - q.x);
  if (ox <= 0) return false;
  const int oy = std::min(q.y + q.h - ay, ay + ah - q.y);
  return oy > 0 && ox + oy > ab + q.b;
}

/// Is the piece `a`, moved by (dx, dy), off the tray or in another of `all`?
bool blockedAt(const std::vector<Placed>& all, const Placed& a, int dx, int dy, int W, int H) {
  const int x = a.x + dx, y = a.y + dy;
  if (x < 0 || y < 0 || x + a.w > W || y + a.h > H) return true;
  for (const Placed& q : all) {
    if (q.i != a.i && overlap(x, y, a.w, a.h, a.b, q)) return true;
  }
  return false;
}

/// A subtree handed to a thread: the pieces placed so far and where to go on.
struct Task {
  std::vector<Placed> placed;
  unsigned used = 0;
  int lastKey = 0, lastX = -1;
};

/// What the threads share: when to stop.
struct Shared {
  std::atomic<bool> stop{false};
  std::atomic<bool> timedOut{false};
  std::atomic<i64> found{0};
  i64 limit = 0;
  bool hasDeadline = false;
  Clock::time_point deadline;
};

class Search {
 public:
  Search(const Problem& problem, Shared& shared) : P(problem), sh(shared) {}

  std::vector<Placed> placed;
  Metrics m;
  std::vector<Packing> out;
  std::vector<Task>* collect = nullptr;  // set: nodes at collectDepth become tasks
  std::size_t collectDepth = 0;

  /// Places the next piece after the last one, whose place in the order is
  /// (lastKey, lastX): the key is the bottom's height, or in order of centers
  /// twice the center's height.
  void step(unsigned used, int lastKey, int lastX) {
    if (sh.stop.load(std::memory_order_relaxed)) return;
    ++m.nodes;
    ++m.nodesAtDepth[placed.size()];
    if ((m.nodes & 0xFFF) == 0 && sh.hasDeadline && Clock::now() >= sh.deadline) {
      sh.timedOut = true;
      sh.stop = true;
      return;
    }

    // A piece nothing holds yet needs a later piece beside it, and no later
    // piece starts below lastLow.
    int ceiling = P.H + 1;
    for (const Placed& a : placed) {
      if (!held(a)) ceiling = std::min(ceiling, a.y + a.h);
    }
    if (static_cast<int>(placed.size()) == P.n) {
      if (ceiling <= P.H) {
        ++m.cutUnheldAtEnd;
        return;
      }
      emit();
      return;
    }
    int low = INT_MAX, tallest = 0;
    for (int i = 0; i < P.n; ++i) {
      if (used & (1u << i)) continue;
      low = std::min(low, P.minSide[i]);
      tallest = std::max(tallest, P.maxSide[i]);
    }
    // In order of centers a piece of height h and key k starts at (k - h) / 2.
    const auto lowestStart = [&](int key) { return P.center ? std::max(0, (key - tallest + 1) / 2) : key; };
    const int lastLow = lastKey <= 0 ? 0 : lowestStart(lastKey);
    if (ceiling <= lastLow) {
      ++m.cutCeiling;
      return;
    }
    if (collect != nullptr && placed.size() == collectDepth) {
      collect->push_back({placed, used, lastKey, lastX});
      return;
    }

    // In order of bottoms no later piece starts below yNext(y): what is bare under it, left of x,
    // stays bare.
    const auto yNext = [&](int y) {
      int t = y + low;
      for (const Placed& p : placed) {
        if (p.y + p.h > y) t = std::min(t, p.y + p.h);
      }
      return std::max(y, t - P.give);
    };
    const auto waste = [&](int y, int x) {
      const int yn = yNext(y);
      return static_cast<i64>(P.W) * y - covered(0, 0, P.W, y) + static_cast<i64>(x) * (yn - y) -
             covered(0, y, x, yn);
    };

    // In order of centers: no later piece starts below `floor`, so what is
    // bare under it stays bare.
    const auto bareBelow = [&](int floor) { return static_cast<i64>(P.W) * floor - covered(0, 0, P.W, floor); };
    const int lastY = lastKey;  // in order of bottoms

    for (const int x : P.xs) {
      if (P.bound && !P.center && waste(lastY, x) > P.slack) {
        ++m.cutWasteRow;
        break;
      }
      for (int i = 0; i < P.n; ++i) {
        if (used & (1u << i)) continue;
        // Copies of a size are placed in one order only.
        if (P.prevCopy[i] >= 0 && !(used & (1u << P.prevCopy[i]))) continue;
        for (const auto& [w, h] : P.turns[i]) {
          ++m.tried;
          if (x + w > P.W) {
            ++m.cutOffTray;
            continue;
          }
          // What holds the piece up is placed already, so x decides y.
          int y = 0;
          for (const Placed& c : placed) {
            const int ox = std::min(c.x + c.w - x, x + w - c.x);
            if (ox > 0) y = std::max(y, c.y + c.h - std::max(0, P.bevel[i] + c.b - ox));
          }
          if (y + h > P.H) {
            ++m.cutOffTray;
            continue;
          }
          const int key = P.center ? 2 * y + h : y;
          if (key < lastKey || (key == lastKey && x <= lastX)) {
            ++m.cutOrder;
            continue;
          }
          // Nothing from this piece on starts below `floor` (in order of bottoms: y).
          const int floor = lowestStart(key);
          if (floor >= ceiling) {
            ++m.cutAboveCeiling;
            continue;
          }
          if (P.bound && (P.center ? bareBelow(floor) > P.slack : y > lastY && waste(y, x) > P.slack)) {
            ++m.cutWaste;
            continue;
          }
          const Placed piece{x, y, w, h, P.bevel[i], i};
          if (P.pinned && !pinnedNow(piece) && !roomForHolder(piece, used | (1u << i))) {
            ++m.cutNoHolderRoom;
            continue;
          }
          ++m.placed;
          placed.push_back(piece);
          step(used | (1u << i), key, x);
          placed.pop_back();
        }
      }
    }
  }

 private:
  const Problem& P;
  Shared& sh;

  /// The area of the placed pieces' rectangles inside a rectangle.
  i64 covered(int x0, int y0, int x1, int y1) const {
    i64 a = 0;
    for (const Placed& p : placed) {
      const int ox = std::min(x1, p.x + p.w) - std::max(x0, p.x);
      if (ox <= 0) continue;
      const int oy = std::min(y1, p.y + p.h) - std::max(y0, p.y);
      if (oy > 0) a += static_cast<i64>(ox) * oy;
    }
    return a;
  }

  /// Can the piece slide no further: not one step right and then one down?
  bool pinnedNow(const Placed& a) const {
    return blockedAt(placed, a, 1, 0, P.W, P.H) || blockedAt(placed, a, 1, -1, P.W, P.H);
  }

  /// Is the piece held by what is placed: from the left, and when pinned is
  /// asked for, against sliding right and down?
  bool held(const Placed& a) const {
    if (!blockedAt(placed, a, -1, 0, P.W, P.H)) return false;
    return !P.pinned || pinnedNow(a);
  }

  /// A piece that can still slide needs a later piece at its right, whose
  /// left edge is no more than `give` inside the piece's right edge.
  bool roomForHolder(const Placed& a, unsigned usedAfter) const {
    int lowW = INT_MAX;
    for (int i = 0; i < P.n; ++i) {
      if (!(usedAfter & (1u << i))) lowW = std::min(lowW, P.minWidth[i]);
    }
    return lowW != INT_MAX && a.x + a.w - P.give + lowW <= P.W;
  }

  void emit() {
    ++m.packings;
    Packing p = placed;
    std::sort(p.begin(), p.end(), [](const Placed& a, const Placed& b) { return a.i < b.i; });
    out.push_back(std::move(p));
    if (sh.limit && sh.found.fetch_add(1) + 1 >= sh.limit) sh.stop = true;
  }
};

// ------------------------------------------------------------ arrangements

/// For two pieces, which of the eight lines keep them apart: one bit a line.
unsigned apartMask(const Placed& a, const Placed& b) {
  const int aRight = a.x + a.w, aTop = a.y + a.h, bRight = b.x + b.w, bTop = b.y + b.h, s = a.b + b.b;
  return static_cast<unsigned>(b.x >= aRight) | static_cast<unsigned>(a.x >= bRight) << 1 |
         static_cast<unsigned>(b.y >= aTop) << 2 | static_cast<unsigned>(a.y >= bTop) << 3 |
         static_cast<unsigned>((aRight - b.x) + (aTop - b.y) <= s) << 4 |
         static_cast<unsigned>((bRight - a.x) + (aTop - b.y) <= s) << 5 |
         static_cast<unsigned>((aRight - b.x) + (bTop - a.y) <= s) << 6 |
         static_cast<unsigned>((bRight - a.x) + (bTop - a.y) <= s) << 7;
}

/// Pushes every piece down and left one step at a time until nothing moves
/// (and, pinned, right-and-down too), as the search's packings are.
void settle(Packing& p, const Problem& P) {
  bool moved = true;
  while (moved) {
    moved = false;
    for (Placed& a : p) {
      while (!blockedAt(p, a, 0, -1, P.W, P.H)) {
        --a.y;
        moved = true;
      }
      while (!blockedAt(p, a, -1, 0, P.W, P.H)) {
        --a.x;
        moved = true;
      }
      if (P.pinned && !blockedAt(p, a, 1, 0, P.W, P.H) && !blockedAt(p, a, 1, -1, P.W, P.H)) {
        ++a.x;
        --a.y;
        moved = true;
      }
    }
  }
}

/// Copies of a size given their places in the order the search places them.
void orderCopies(Packing& p, const Problem& P) {
  for (bool swapped = true; swapped;) {  // a bubble sort along each chain of copies; the chains are short
    swapped = false;
    for (int k = 1; k < P.n; ++k) {
      if (P.prevCopy[k] < 0) continue;
      Placed& hi = p[k];
      Placed& lo = p[P.prevCopy[k]];
      const auto key = [&](const Placed& a) { return std::pair(P.center ? 2 * a.y + a.h : a.y, a.x); };
      if (key(hi) < key(lo)) {
        std::swap(hi, lo);
        std::swap(hi.i, lo.i);
        swapped = true;
      }
    }
  }
}

std::vector<int> keyOf(const Packing& p) {
  std::vector<int> key;
  for (const Placed& a : p) key.insert(key.end(), {a.x, a.y, a.w, a.h});
  return key;
}

struct Groups {
  bool done = false;
  i64 byMoves = 0;        // groups joined by the same-lines rule alone
  i64 arrangements = 0;   // those joined again by the tray's turns and mirror images
  i64 imagesNotFound = 0; // a settled image the search did not list: 0 unless cut short
  double seconds = 0;
};

Groups groupPackings(const std::vector<Packing>& all, const Problem& P) {
  Groups g;
  const auto start = Clock::now();
  const std::size_t count = all.size();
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

  // The same arrangement, the pieces moved without lifting: the pieces turned
  // the same way and every pair kept apart by a line both packings share.
  std::map<std::vector<int>, std::vector<std::size_t>> byTurns;
  std::vector<std::vector<unsigned char>> masks(count);
  for (std::size_t k = 0; k < count; ++k) {
    std::vector<int> turns;
    for (const Placed& a : all[k]) turns.push_back(a.w);
    byTurns[turns].push_back(k);
    for (int i = 0; i < P.n; ++i) {
      for (int j = i + 1; j < P.n; ++j) masks[k].push_back(static_cast<unsigned char>(apartMask(all[k][i], all[k][j])));
    }
  }
  for (const auto& [turns, members] : byTurns) {
    for (std::size_t a = 0; a < members.size(); ++a) {
      for (std::size_t b = a + 1; b < members.size(); ++b) {
        const auto& ma = masks[members[a]];
        const auto& mb = masks[members[b]];
        bool same = true;
        for (std::size_t k = 0; k < ma.size() && same; ++k) same = (ma[k] & mb[k]) != 0;
        if (same) parent[find(members[a])] = find(members[b]);
      }
    }
  }
  g.byMoves = groupCount();

  // The tray turned or mirrored, the pieces settled again.
  std::map<std::vector<int>, std::size_t> index;
  for (std::size_t k = 0; k < count; ++k) index[keyOf(all[k])] = k;
  for (std::size_t k = 0; k < count; ++k) {
    for (int image = 1; image < (P.W == P.H && P.turn ? 8 : 4); ++image) {  // the diagonal mirror turns the pieces
      const bool fx = image & 1, fy = image & 2, swap = image & 4;
      if (swap && P.fixedPiece >= 0) continue;  // would turn the piece that is never turned
      Packing p = all[k];
      for (Placed& a : p) {
        if (fx) a.x = P.W - a.x - a.w;
        if (fy) a.y = P.H - a.y - a.h;
        if (swap) {
          std::swap(a.x, a.y);
          std::swap(a.w, a.h);
        }
      }
      settle(p, P);
      orderCopies(p, P);
      const auto hit = index.find(keyOf(p));
      if (hit == index.end()) {
        ++g.imagesNotFound;
      } else {
        parent[find(hit->second)] = find(k);
      }
    }
  }
  g.arrangements = groupCount();
  g.seconds = std::chrono::duration<double>(Clock::now() - start).count();
  g.done = true;
  return g;
}

// ------------------------------------------------------------------ main

const char* kHelp = R"(tray_lab PUZZLE.txt [options]

The puzzle file: lines "Name - X - Y" or "Name - X - Y - Bevel" in millimeters;
the line named Tray is the tray.

The puzzle:
  --bevel MM         this bevel for every piece (0: plain rectangles)
  --tray W [H]       this tray in place of the file's (one number: a square)
  --step MM          the lattice step (default: the largest of 1, 0.5, 0.1,
                     0.05, 0.02, 0.01 ... that divides every length)
  --no-turn          pieces are not turned
The search:
  --slide lattice    settled: no piece can move a step down or left (default)
  --slide pinned     and no piece can slide a step right and then a step down
  --order bottom     pieces placed in order of their lower left corners: needs
                     every height to be at least its bevel plus the largest
  --order center     in order of their centers' heights: any sizes, a weaker bound
  --order auto       bottom where it is safe, else center (default)
  --fix-transpose    square tray: one piece of a size no other has is never
                     turned (finds every arrangement or its mirror image)
  --no-bound         the bare-area bound off
  --threads N        N threads (0: every core); the result does not depend on N
  --split-depth D    the first D placements become the threads' tasks (default 2)
  --limit N          stop after N packings
  --time-limit S     stop after S seconds
The output:
  --print            a line "packing x y w h ..." for each packing, in steps,
                     the pieces in the file's order
  --json             the metrics as one JSON line in place of the table
  --no-groups        do not group the packings into arrangements
  --svg FILE         a drawing of the first packing found
)";

Options readOptions(int argc, char** argv) {
  Options opt;
  const auto value = [&](int& k) -> std::string {
    if (k + 1 >= argc) fail(std::string("missing value after ") + argv[k]);
    return argv[++k];
  };
  for (int k = 1; k < argc; ++k) {
    const std::string a = argv[k];
    if (a == "--help" || a == "-h") {
      std::fputs(kHelp, stdout);
      std::exit(0);
    } else if (a == "--bevel") {
      opt.bevelMm = std::stod(value(k));
    } else if (a == "--tray") {
      opt.trayW = std::stod(value(k));
      if (k + 1 < argc && std::isdigit(static_cast<unsigned char>(argv[k + 1][0]))) opt.trayH = std::stod(value(k));
    } else if (a == "--step") {
      opt.stepMm = std::stod(value(k));
    } else if (a == "--no-turn") {
      opt.turn = false;
    } else if (a == "--slide") {
      const std::string v = value(k);
      if (v != "lattice" && v != "pinned") fail("--slide takes lattice or pinned");
      opt.pinned = v == "pinned";
    } else if (a == "--order") {
      opt.order = value(k);
      if (opt.order != "bottom" && opt.order != "center" && opt.order != "auto") fail("--order takes bottom, center or auto");
    } else if (a == "--fix-transpose") {
      opt.fixTranspose = true;
    } else if (a == "--no-bound") {
      opt.bound = false;
    } else if (a == "--threads") {
      opt.threads = std::stoi(value(k));
    } else if (a == "--split-depth") {
      opt.splitDepth = std::stoi(value(k));
    } else if (a == "--limit") {
      opt.limit = std::stoll(value(k));
    } else if (a == "--time-limit") {
      opt.timeLimit = std::stod(value(k));
    } else if (a == "--print") {
      opt.print = true;
    } else if (a == "--json") {
      opt.json = true;
    } else if (a == "--no-groups") {
      opt.groups = false;
    } else if (a == "--svg") {
      opt.svg = value(k);
    } else if (!a.empty() && a[0] == '-') {
      fail("unknown option " + a + " (see --help)");
    } else {
      opt.file = a;
    }
  }
  if (opt.file.empty()) fail("no puzzle file (see --help)");
  if (opt.threads <= 0) opt.threads = static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
  return opt;
}

/// Draws a packing from above: the tray, and each piece's outline with its name.
void writeSvg(const std::string& path, const Packing& p, const Puzzle& pz, const Problem& P) {
  static const char* colors[] = {"#8ecae6", "#ffb703", "#90be6d", "#f28482", "#b8a1e3", "#f9c74f",
                                 "#84dcc6", "#f4a261", "#a8dadc", "#e5989b", "#cdb4db", "#bde0fe"};
  const double mm = static_cast<double>(pz.stepUm) / 1000.0, k = 8.0, pad = 10.0;  // k: pixels a millimeter
  const double width = P.W * mm * k + 2 * pad, height = P.H * mm * k + 2 * pad;
  std::FILE* f = std::fopen(path.c_str(), "w");
  if (f == nullptr) fail("cannot write " + path);
  const auto px = [&](double x) { return pad + x * mm * k; };
  const auto py = [&](double y) { return pad + (P.H - y) * mm * k; };  // y runs up
  std::fprintf(f, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%.0f\" height=\"%.0f\" font-family=\"sans-serif\">\n",
               width, height);
  std::fprintf(f, "<rect width=\"100%%\" height=\"100%%\" fill=\"white\"/>\n");
  std::fprintf(f, "<rect x=\"%.2f\" y=\"%.2f\" width=\"%.2f\" height=\"%.2f\" fill=\"#eee\" stroke=\"#333\" stroke-width=\"2\"/>\n",
               px(0), py(P.H), P.W * mm * k, P.H * mm * k);
  for (const Placed& a : p) {
    const double l = a.x, r = a.x + a.w, b = a.y, t = a.y + a.h, c = a.b;
    const double pts[8][2] = {{l + c, b}, {r - c, b}, {r, b + c}, {r, t - c}, {r - c, t}, {l + c, t}, {l, t - c}, {l, b + c}};
    std::fprintf(f, "<polygon fill=\"%s\" stroke=\"#333\" stroke-width=\"1\" points=\"", colors[a.i % 12]);
    for (const auto& q : pts) std::fprintf(f, "%.2f,%.2f ", px(q[0]), py(q[1]));
    std::fprintf(f, "\"/>\n<text x=\"%.2f\" y=\"%.2f\" font-size=\"%.1f\" text-anchor=\"middle\" dominant-baseline=\"middle\">%s</text>\n",
                 px((l + r) / 2), py((b + t) / 2), std::min(14.0, a.w * mm * k / 4), pz.pieces[a.i].name.c_str());
  }
  std::fprintf(f, "</svg>\n");
  std::fclose(f);
}

std::string depthList(const Metrics& m, int n) {
  std::string s;
  for (int d = 0; d <= n; ++d) s += (d ? " " : "") + std::to_string(m.nodesAtDepth[d]);
  return s;
}

}  // namespace

int main(int argc, char** argv) {
  const Options opt = readOptions(argc, argv);
  const Puzzle pz = readPuzzle(opt);
  const Problem P = makeProblem(pz, opt);
  const double mm = static_cast<double>(pz.stepUm) / 1000.0;

  std::vector<Packing> packings;
  Metrics total;
  Shared shared;
  shared.limit = opt.limit;
  std::vector<double> taskSeconds;
  double threadSeconds = 0;
  const auto start = Clock::now();
  if (opt.timeLimit > 0) {
    shared.hasDeadline = true;
    shared.deadline = start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(opt.timeLimit));
  }

  if (P.slack >= 0) {
    // The first placements, in the search's own order, become the tasks; the
    // tasks' packings are joined in that order, so the list is the same for
    // any number of threads.
    std::vector<Task> tasks;
    Search splitter(P, shared);
    if (opt.threads > 1) {
      splitter.collect = &tasks;
      splitter.collectDepth = static_cast<std::size_t>(std::clamp(opt.splitDepth, 1, std::max(1, P.n - 1)));
    }
    splitter.step(0, 0, -1);
    total.add(splitter.m);
    packings = std::move(splitter.out);

    std::vector<std::vector<Packing>> found(tasks.size());
    std::vector<Metrics> metrics(tasks.size());
    taskSeconds.assign(tasks.size(), 0.0);
    std::atomic<std::size_t> next{0};
    const auto work = [&] {
      for (;;) {
        const std::size_t k = next.fetch_add(1);
        if (k >= tasks.size()) return;
        const auto t0 = Clock::now();
        Search s(P, shared);
        s.placed = tasks[k].placed;
        s.step(tasks[k].used, tasks[k].lastKey, tasks[k].lastX);
        // The task's own node was counted when the splitter reached it.
        if (s.m.nodes > 0) {  // not when the run was stopped before the task began
          --s.m.nodes;
          --s.m.nodesAtDepth[tasks[k].placed.size()];
        }
        found[k] = std::move(s.out);
        metrics[k] = s.m;
        taskSeconds[k] = std::chrono::duration<double>(Clock::now() - t0).count();
      }
    };
    std::vector<std::thread> pool;
    for (int t = 0; t < opt.threads && !tasks.empty(); ++t) pool.emplace_back(work);
    for (std::thread& t : pool) t.join();
    for (std::size_t k = 0; k < tasks.size(); ++k) {
      total.add(metrics[k]);
      threadSeconds += taskSeconds[k];
      packings.insert(packings.end(), found[k].begin(), found[k].end());
    }
  }
  const double wall = std::chrono::duration<double>(Clock::now() - start).count();
  if (taskSeconds.empty()) threadSeconds = wall;

  const char* status = shared.timedOut ? "time limit" : (opt.limit && total.packings >= opt.limit) ? "limit" : "finished";
  Groups groups;
  if (opt.groups && packings.size() <= 20000) groups = groupPackings(packings, P);

  if (!opt.svg.empty() && !packings.empty()) writeSvg(opt.svg, packings.front(), pz, P);
  if (opt.print) {
    for (const Packing& p : packings) {
      std::printf("packing");
      for (const Placed& a : p) std::printf(" %d %d %d %d", a.x, a.y, a.w, a.h);
      std::printf("\n");
    }
  }

  const double trayArea = static_cast<double>(P.W) * P.H;
  const double longest = taskSeconds.empty() ? 0.0 : *std::max_element(taskSeconds.begin(), taskSeconds.end());
  const double rate = threadSeconds > 0 ? static_cast<double>(total.nodes) / threadSeconds : 0.0;
  int maxB = 0;
  for (const int b : P.bevel) maxB = std::max(maxB, b);

  if (opt.json) {
    std::printf(
        "{\"file\":\"%s\",\"step_mm\":%g,\"tray_steps\":[%d,%d],\"pieces\":%d,\"max_bevel_steps\":%d,"
        "\"turn\":%s,\"slide\":\"%s\",\"order\":\"%s\",\"fix_transpose\":%s,\"fixed_piece\":%d,\"bound\":%s,\"threads\":%d,"
        "\"split_depth\":%d,\"spare_area_mm2\":%.4f,\"left_edges\":%zu,\"status\":\"%s\",\"packings\":%lld,"
        "\"grouped\":%s,\"by_moves\":%lld,\"arrangements\":%lld,\"images_not_found\":%lld,"
        "\"wall_s\":%.4f,\"thread_s\":%.4f,\"group_s\":%.4f,\"nodes\":%lld,\"nodes_per_thread_s\":%.0f,"
        "\"tried\":%lld,\"placed\":%lld,\"cut_ceiling\":%lld,\"cut_unheld_at_end\":%lld,"
        "\"cut_waste_row\":%lld,\"cut_waste\":%lld,\"cut_off_tray\":%lld,\"cut_above_ceiling\":%lld,"
        "\"cut_order\":%lld,\"cut_no_holder_room\":%lld,\"tasks\":%zu,\"longest_task_s\":%.4f,"
        "\"nodes_at_depth\":[%s]}\n",
        opt.file.c_str(), mm, P.W, P.H, P.n, maxB, opt.turn ? "true" : "false", opt.pinned ? "pinned" : "lattice",
        P.center ? "center" : "bottom",
        opt.fixTranspose ? "true" : "false", P.fixedPiece, opt.bound ? "true" : "false", opt.threads, opt.splitDepth,
        static_cast<double>(P.slack) * mm * mm, P.xs.size(), status, total.packings, groups.done ? "true" : "false",
        groups.byMoves, groups.arrangements, groups.imagesNotFound, wall, threadSeconds, groups.seconds, total.nodes,
        rate, total.tried, total.placed, total.cutCeiling, total.cutUnheldAtEnd, total.cutWasteRow, total.cutWaste,
        total.cutOffTray, total.cutAboveCeiling, total.cutOrder, total.cutNoHolderRoom, taskSeconds.size(), longest,
        [&] {
          std::string s = depthList(total, P.n);
          std::replace(s.begin(), s.end(), ' ', ',');
          return s;
        }().c_str());
    return 0;
  }

  std::printf("puzzle            %s\n", opt.file.c_str());
  std::printf("tray              %g x %g mm (%d x %d steps of %g mm)\n", P.W * mm, P.H * mm, P.W, P.H, mm);
  std::printf("pieces            %d, largest bevel %g mm, turning %s\n", P.n, maxB * mm, opt.turn ? "on" : "off");
  std::printf("spare area        %.2f mm2 (%.2f %% of the tray)\n", static_cast<double>(P.slack) * mm * mm,
              100.0 * static_cast<double>(P.slack) / trayArea);
  std::printf("variant           slide %s, order %s, bound %s, fix-transpose %s", opt.pinned ? "pinned" : "lattice",
              P.center ? "center" : "bottom", opt.bound ? "on" : "off", opt.fixTranspose ? "on" : "off");
  if (opt.fixTranspose) {
    std::printf(P.fixedPiece >= 0 ? " (%s never turned)" : " (no piece to fix: no effect)",
                P.fixedPiece >= 0 ? pz.pieces[P.fixedPiece].name.c_str() : "");
  }
  std::printf("\nthreads           %d, split depth %d, %zu tasks, longest %.3f s\n", opt.threads, opt.splitDepth,
              taskSeconds.size(), longest);
  std::printf("left edges        %zu candidates of %d lattice columns\n", P.xs.size(), P.W + 1);
  std::printf("\n");
  std::printf("status            %s\n", status);
  std::printf("packings          %lld\n", total.packings);
  if (groups.done) {
    std::printf("arrangements      %lld (by moves alone %lld; images not found %lld; grouped in %.3f s)\n",
                groups.arrangements, groups.byMoves, groups.imagesNotFound, groups.seconds);
  } else {
    std::printf("arrangements      not grouped\n");
  }
  std::printf("wall time         %.3f s\n", wall);
  std::printf("thread time       %.3f s (the threads' search times added up)\n", threadSeconds);
  std::printf("nodes             %lld (%.2f million a thread second)\n", total.nodes, rate / 1e6);
  std::printf("tried             %lld (left edge, piece, turn)\n", total.tried);
  std::printf("placed            %lld\n", total.placed);
  std::printf("cut: off tray     %lld\n", total.cutOffTray);
  std::printf("cut: order        %lld\n", total.cutOrder);
  std::printf("cut: above ceil.  %lld\n", total.cutAboveCeiling);
  std::printf("cut: waste        %lld placements, %lld rows ended\n", total.cutWaste, total.cutWasteRow);
  std::printf("cut: no holder    %lld (pinned only)\n", total.cutNoHolderRoom);
  std::printf("dead: ceiling     %lld nodes\n", total.cutCeiling);
  std::printf("dead: unheld end  %lld full packings\n", total.cutUnheldAtEnd);
  std::printf("nodes by depth    %s\n", depthList(total, P.n).c_str());
  return 0;
}
