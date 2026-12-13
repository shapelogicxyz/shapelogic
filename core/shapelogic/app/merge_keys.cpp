// SPDX-License-Identifier: GPL-3.0-or-later
// The keys of a merge (merge_keys.h): a shape's content, a problem's
// definition text, the solution key, and solutions moved to other hotspots.
#include "shapelogic/app/merge_keys.h"

#include "shapelogic/base/clone_ptr.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/solve/matrix_build.h"
#include "shapelogic/solve/solve_session.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <unordered_map>
#include <utility>

namespace sl::app {

void MergeHasher::text(std::string_view s) {
  std::size_t at = 0;
  for (; at + 8 <= s.size(); at += 8) {
    std::uint64_t w = 0;
    std::memcpy(&w, s.data() + at, 8);
    u64(w);
  }
  if (at < s.size()) {
    std::uint64_t w = 0;
    std::memcpy(&w, s.data() + at, s.size() - at);
    u64(w);
  }
  u64(s.size());
}

MergeKey MergeHasher::value() const {
  const auto finish = [](std::uint64_t h) {
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 32;
    return h;
  };
  return MergeKey{finish(hi_), finish(lo_ ^ hi_)};
}

MergeKey shapeContentKey(const Voxel& shape, std::span<const unsigned int> colors) {
  // a color of the other puzzle that this one lacks: apart from every place
  constexpr std::uint64_t kForeign = std::uint64_t{1} << 32;
  MergeHasher h;
  h.u64(shape.getX());
  h.u64(shape.getY());
  h.u64(shape.getZ());
  const unsigned int cells = shape.getXYZ();
  for (unsigned int i = 0; i < cells; i++) {
    const int state = shape.getState(i);
    if (state == Voxel::kEmpty) {
      // (an empty cell is written "_" whatever its other bits hold)
      h.u64(0);
      continue;
    }
    // the color's place + 1; 0 for the neutral color
    std::uint64_t color = shape.getColor(i);
    if (color != 0 && !colors.empty()) {
      const std::uint64_t place = color - 1;
      color = place < colors.size() && colors[place] != kNoPlace
                  ? std::uint64_t{colors[place]} + 1
                  : kForeign + place;
    }
    h.u64((color << 2) | static_cast<std::uint64_t>(state));
  }
  return h.value();
}

std::string problemDefinitionText(const Puzzle& puzzle, const Problem& problem,
                                  const DefinitionNames& names) {
  const io::PlaceNames by{names.shapes, names.colors, names.rodSets};
  const auto unnamed = [&](std::uint32_t place) {
    return place < names.colors.size() && names.colors[place] == kNoName;
  };
  const bool any = std::ranges::any_of(problem.getColorConstraints(), [&](std::uint32_t rule) {
    return unnamed(rule >> 16) || unnamed(rule & 0xFFFFU);
  });
  // A sliding problem's hole limit is no part of what it is: a solve sets
  // it from the board and the pieces as it starts (sliding::syncMaxHoles),
  // so a copy that was solved has one and a copy that never was has none.
  const bool holes = sliding::isSliding(puzzle) && problem.maxHolesDefined();
  if (!any && !holes) {
    return io::problemDefinitionText(puzzle, problem, &by);
  }
  // without the rules of the colors the other puzzle lacks
  Problem def = problem.copyDefinition();
  if (holes) {
    def.setMaxHolesInvalid();
  }
  for (const std::uint32_t rule : problem.getColorConstraints()) {
    if (unnamed(rule >> 16) || unnamed(rule & 0xFFFFU)) {
      def.disallowPlacement(puzzle, (rule >> 16) + 1, (rule & 0xFFFFU) + 1);
    }
  }
  return io::problemDefinitionText(puzzle, def, &by);
}

// ---- the solution key --------------------------------------------------------------

namespace {

// A shape turned by one transformation: what tells a piece placed so.
struct Turned {
  // The shape can take the transformation (some cannot, on the sphere grid).
  bool ok = false;
  // The smallest transformation with the same look: the cells' places
  // below say nothing of their colors.
  unsigned char look = 0;
  // The turned shape's cells, from the low corner of the box around them.
  MergeKey cells;
  // That corner, from the hotspot: a piece placed at p has it at p + anchor.
  std::array<int, 3> anchor{};
  // The cells, from the hotspot.
  std::vector<std::array<int, 3>> offsets;
};

// The hotspot a solution's places are of: the shape's own; a stacking
// disc's is its center wherever the shape has it (a disc stands on its rod
// by its center: stacking::ensureHotspot, as a solve and the playback put
// it).
std::array<int, 3> placedBy(const Voxel& shape, bool stack) {
  if (stack && shape.getDiskSize() != 0) {
    const int r = asInt(shape.getDiskSize());
    return {r, r, 0};
  }
  return {shape.getHx(), shape.getHy(), shape.getHz()};
}

// The shapes of one puzzle turned, each worked out when first asked for.
class TurnedShapes {
 public:
  explicit TurnedShapes(const Puzzle& puzzle)
      : puzzle_(puzzle),
        stack_(stacking::isStacking(puzzle)),
        orientations_(puzzle.getGridType().getSymmetries().getNumTransformationsMirror()),
        byShape_(puzzle.getNumberOfShapes()) {}

  // Shape `shape` turned by `t`; null for a number that names no shape or
  // no transformation of the grid.
  [[nodiscard]] const Turned* of(unsigned int shape, unsigned int t) {
    if (shape >= byShape_.size() || t >= orientations_) {
      return nullptr;
    }
    std::vector<std::unique_ptr<Turned>>& list = byShape_[shape];
    if (list.empty()) {
      list.resize(orientations_);
    }
    if (list[t] == nullptr) {
      list[t] = make(puzzle_.getShape(shape), t);
    }
    return list[t].get();
  }

 private:
  [[nodiscard]] std::unique_ptr<Turned> make(const Voxel& shape, unsigned int t) const {
    auto e = std::make_unique<Turned>();
    // as Assembly::createSpace places a piece: the shape turned, its
    // hotspot carried along
    const std::unique_ptr<Voxel> v = shape.clone();
    const std::array<int, 3> by = placedBy(shape, stack_);
    v->setHotspot(by[0], by[1], by[2]);
    if (!v->transform(t)) {
      return e;
    }
    e->ok = true;
    e->look = shape.normalizeTransformation(static_cast<unsigned char>(t));
    const std::array<int, 3> hot{v->getHx(), v->getHy(), v->getHz()};
    const std::array<int, 3> low{asInt(v->boundX1()), asInt(v->boundY1()), asInt(v->boundZ1())};
    e->anchor = {low[0] - hot[0], low[1] - hot[1], low[2] - hot[2]};
    MergeHasher h;
    for (unsigned int z = 0; z < v->getZ(); z++) {
      for (unsigned int y = 0; y < v->getY(); y++) {
        for (unsigned int x = 0; x < v->getX(); x++) {
          if (v->isEmpty(x, y, z)) {
            continue;
          }
          const std::array<int, 3> at{asInt(x), asInt(y), asInt(z)};
          e->offsets.push_back({at[0] - hot[0], at[1] - hot[1], at[2] - hot[2]});
          h.i64(at[0] - low[0]);
          h.i64(at[1] - low[1]);
          h.i64(at[2] - low[2]);
        }
      }
    }
    h.u64(e->offsets.size());
    e->cells = h.value();
    return e;
  }

  const Puzzle& puzzle_;
  bool stack_;
  unsigned int orientations_;
  std::vector<std::vector<std::unique_ptr<Turned>>> byShape_;
};

// What a piece that is not placed counts as, and what starts the form of a
// placement that names no orientation its shape can take (a damaged file's:
// told by its numbers alone).
constexpr MergeKey kUnplacedForm{0x5D1E6A0F3C7B9241ULL, 0x1B2F7C9D4E3A6085ULL};
constexpr std::uint64_t kRawTag = 0x7261772D706C6163ULL;
constexpr std::uint64_t kPathTag = 0x706174682D6B6579ULL;

// A piece turned as `e` with its hotspot at (x, y, z): the look, the cells
// and where they lie. No hotspot is left in it.
void feedPlaced(MergeHasher& h, const Turned& e, int x, int y, int z) {
  h.u64(e.look);
  h.u64(e.cells.hi);
  h.u64(e.cells.lo);
  h.i64(std::int64_t{x} + e.anchor[0]);
  h.i64(std::int64_t{y} + e.anchor[1]);
  h.i64(std::int64_t{z} + e.anchor[2]);
}

void feedRaw(MergeHasher& h, unsigned int t, int x, int y, int z) {
  h.u64(kRawTag);
  h.u64(t);
  h.i64(x);
  h.i64(y);
  h.i64(z);
}

MergeKey placedForm(const Turned& e, int x, int y, int z) {
  MergeHasher h;
  feedPlaced(h, e, x, y, z);
  return h.value();
}

MergeKey rawForm(unsigned int t, int x, int y, int z) {
  MergeHasher h;
  feedRaw(h, t, x, y, z);
  return h.value();
}

bool hasRanges(const Problem& problem) {
  return std::ranges::any_of(problem.getParts(),
                             [](const Part& part) { return part.min != part.max; });
}

// The mirror twins among a problem's pieces when the solver drops mirror
// images for it, as the assemblers ask (DlxMatrix::prepare,
// Assembler1::prepare): the result mirrors onto itself, and every piece is
// its own mirror image or has a twin; with piece ranges the twins found do
// even where a piece has none (an assembly may leave that piece out). Null
// when mirror images are kept apart.
std::unique_ptr<MirrorInfo> mirrorTwins(const Puzzle& puzzle, const Problem& problem) {
  const Symmetries& sym = puzzle.getGridType().getSymmetries();
  if (!sym.symmetryContainsMirror(problem.resultShape(puzzle).selfSymmetries())) {
    return nullptr;
  }
  return mirrorPairs(puzzle, problem, hasRanges(problem));
}

bool stored(const Problem& problem, const char* box) {
  const auto& settings = problem.getSolverOptions();
  const auto it = settings.find(box);
  return it != settings.end() && it->second == "1";
}

}  // namespace

SolutionSymmetry solutionSymmetry(const Puzzle& puzzle, const Problem& problem) {
  if (sliding::isSliding(puzzle) || stacking::isStacking(puzzle) || !problem.resultValid()) {
    return {};
  }
  // every copy kept; and pieces placed with limits on their orientations,
  // which a solve drops no copy of (the matrix asks for no rotation check)
  if (stored(problem, "keepRotations") || (puzzle.tray() && !storedFlipPieces(problem))) {
    return {};
  }
  return SolutionSymmetry{true, !stored(problem, "keepMirrors") &&
                                    mirrorTwins(puzzle, problem) != nullptr};
}

struct SolutionKeyer::Impl {
  Impl(const Puzzle& pz, const Problem& pr, SolutionSymmetry asked)
      : puzzle(pz),
        problem(pr),
        turned(pz),
        sliding(sliding::isSliding(pz)),
        stacking(stacking::isStacking(pz)),
        plainTurns(pz.getGridType().getSymmetries().getNumTransformations()) {
    for (unsigned int i = 0; i < problem.getNumberOfParts(); i++) {
      partFirst.push_back(pieces);
      for (unsigned int j = 0; j < problem.getPartMaximum(i); j++) {
        partOf.push_back(i);
        shapeOf.push_back(problem.getShapeIdOfPart(i));
      }
      pieces += problem.getPartMaximum(i);
    }
    turns.push_back(0);
    if (sliding || stacking || !asked.rotations || !problem.resultValid()) {
      return;
    }
    const Symmetries& sym = puzzle.getGridType().getSymmetries();
    const Symmetry resultSym = problem.resultShape(puzzle).selfSymmetries();
    for (unsigned int t = 1; t < plainTurns; t++) {
      if (sym.symmetrieContainsTransformation(resultSym, t)) {
        turns.push_back(static_cast<unsigned char>(t));
      }
    }
    symmetry.rotations = true;
    if (!asked.mirrors) {
      return;
    }
    mirror = mirrorTwins(puzzle, problem);
    if (mirror == nullptr) {
      return;
    }
    // one mirror of the result's: the others are it and a rotation
    for (unsigned int t = plainTurns; t < sym.getNumTransformationsMirror(); t++) {
      if (sym.symmetrieContainsTransformation(resultSym, t)) {
        mirrorTurn = static_cast<unsigned char>(t);
        symmetry.mirrors = true;
        return;
      }
    }
    mirror.reset();
  }

  // ---- assembly puzzles ----

  // A piece placed so, under each of `turns`.
  struct Image {
    MergeKey form;
    bool ok = false;
  };
  struct PlacedAt {
    unsigned int part = 0;
    Placement at;
    bool operator==(const PlacedAt&) const = default;
  };
  struct PlacedHash {
    std::size_t operator()(const PlacedAt& k) const {
      std::uint64_t h = (std::uint64_t{k.part} << 8) | k.at.transformation;
      for (const int v : {k.at.xpos, k.at.ypos, k.at.zpos}) {
        h = (h ^ static_cast<std::uint32_t>(v)) * 0x9E3779B97F4A7C15ULL;
        h ^= h >> 29;
      }
      return static_cast<std::size_t>(h);
    }
  };
  static constexpr std::uint32_t kNoRow = 0xFFFFFFFF;

  [[nodiscard]] Image imageOf(unsigned int shape, const Placement& at) {
    if (at.transformation == kUnplacedTrans) {
      return {};
    }
    const Turned* e = turned.of(shape, at.transformation);
    if (e == nullptr || !e->ok) {
      return {};
    }
    return Image{placedForm(*e, at.xpos, at.ypos, at.zpos), true};
  }

  // The row of `images` for a piece of `part` placed at `at`: its form
  // under each turn, worked out once. A rotation turns each piece by
  // itself (Assembly::transform), so the piece is turned alone, in an
  // assembly of its own; the solutions of a problem share few placements.
  [[nodiscard]] std::uint32_t rowFor(unsigned int part, const Placement& at) {
    const auto [it, fresh] =
        rowOf.try_emplace(PlacedAt{part, at}, static_cast<std::uint32_t>(rowOf.size()));
    const std::uint32_t row = it->second;
    if (!fresh) {
      return row;
    }
    const unsigned int shape = problem.getShapeIdOfPart(part);
    const std::size_t base = images.size();
    images.resize(base + turns.size());
    images[base] = imageOf(shape, at);
    if (turns.size() > 1) {
      const unsigned int slot = partFirst[part];
      Assembly alone(puzzle.getGridType());
      alone.addNonPlacedPieces(0, slot);
      alone.addRawPlacement(at);
      alone.addNonPlacedPieces(slot + 1, pieces - slot - 1);
      Assembly turnedAlone(puzzle.getGridType());
      for (std::size_t k = 1; k < turns.size(); k++) {
        turnedAlone = alone;
        if (turnedAlone.transform(turns[k], puzzle, problem, nullptr)) {
          images[base + k] = imageOf(shape, turnedAlone.getPlacements()[slot]);
        }
      }
    }
    return row;
  }

  // The form of an assembly from its pieces' forms: part by part, the
  // placed pieces of a part sorted (they are interchangeable), then how
  // many of its pieces are not placed (a problem with piece ranges has
  // many of those: 144 of the 150 of the six-piece burrs). None when
  // `form` has none for a piece.
  template <class F>
  [[nodiscard]] std::optional<MergeKey> partsForm(const F& form) {
    MergeHasher h;
    unsigned int p = 0;
    for (unsigned int i = 0; i < partFirst.size(); i++) {
      const unsigned int n = problem.getPartMaximum(i);
      sorted.clear();
      for (unsigned int j = 0; j < n; j++) {
        const std::optional<MergeKey> f = form(p + j);
        if (!f) {
          return std::nullopt;
        }
        if (*f != kUnplacedForm) {
          sorted.push_back(*f);
        }
      }
      if (sorted.size() > 1) {
        std::sort(sorted.begin(), sorted.end());
      }
      for (const MergeKey& f : sorted) {
        h.u64(f.hi);
        h.u64(f.lo);
      }
      h.u64(n - sorted.size());
      p += n;
    }
    return h.value();
  }

  // The smallest form of the assembly whose pieces have `rows`, over the
  // turns; none when no turn gives one.
  [[nodiscard]] std::optional<MergeKey> smallestOverTurns() {
    std::optional<MergeKey> best;
    for (std::size_t k = 0; k < turns.size(); k++) {
      const std::optional<MergeKey> f =
          partsForm([this, k](unsigned int p) -> std::optional<MergeKey> {
            if (rows[p] == kNoRow) {
              return kUnplacedForm;
            }
            const Image& image = images[std::size_t{rows[p]} * turns.size() + k];
            return image.ok ? std::optional<MergeKey>(image.form) : std::nullopt;
          });
      if (f && (!best || *f < *best)) {
        best = f;
      }
    }
    return best;
  }

  void rowsOf(const std::vector<Placement>& at) {
    rows.resize(pieces);
    for (unsigned int p = 0; p < pieces; p++) {
      rows[p] = at[p].transformation == kUnplacedTrans ? kNoRow : rowFor(partOf[p], at[p]);
    }
  }

  // The assembly with the placed pieces of each part before its others, as
  // the assemblers give it and Assembly::transform reads it.
  [[nodiscard]] Assembly placedFirst(const Assembly& a) const {
    const std::vector<Placement>& at = a.getPlacements();
    Assembly out(a.getGridType());
    for (unsigned int i = 0; i < partFirst.size(); i++) {
      const unsigned int n = problem.getPartMaximum(i);
      for (const bool placed : {true, false}) {
        for (unsigned int j = 0; j < n; j++) {
          const Placement& pl = at[partFirst[i] + j];
          if ((pl.transformation != kUnplacedTrans) == placed) {
            out.addRawPlacement(pl);
          }
        }
      }
    }
    return out;
  }

  [[nodiscard]] bool anyMirrored(const std::vector<Placement>& at) const {
    return std::ranges::any_of(at, [this](const Placement& pl) {
      return pl.transformation != kUnplacedTrans && pl.transformation >= plainTurns;
    });
  }

  // An assembly's keys: as it is, under the rotations, under the mirrors
  // too.
  [[nodiscard]] std::array<MergeKey, 3> assemblyKeys(const Assembly& a) {
    const std::vector<Placement>& at = a.getPlacements();
    if (at.size() != pieces) {
      // not this problem's pieces: nothing says which shape a placement is of
      MergeHasher h;
      for (const Placement& pl : at) {
        feedRaw(h, pl.transformation, pl.xpos, pl.ypos, pl.zpos);
      }
      return {h.value(), h.value(), h.value()};
    }
    // the assembly as it is
    bool whole = true;
    own.resize(pieces);
    for (unsigned int p = 0; p < pieces; p++) {
      const Placement& pl = at[p];
      if (pl.transformation == kUnplacedTrans) {
        own[p] = kUnplacedForm;
        continue;
      }
      const Turned* e = turned.of(shapeOf[p], pl.transformation);
      if (e != nullptr && e->ok) {
        own[p] = placedForm(*e, pl.xpos, pl.ypos, pl.zpos);
      } else {
        own[p] = rawForm(pl.transformation, pl.xpos, pl.ypos, pl.zpos);
        whole = false;
      }
    }
    // (`own` has a form for every piece, so there is one of the whole)
    const MergeKey asIs =
        partsForm([this](unsigned int p) -> std::optional<MergeKey> { return own[p]; })
            .value_or(kUnplacedForm);
    // a placement no piece can take is turned by nothing
    if (!whole || (turns.size() == 1 && mirror == nullptr)) {
      return {asIs, asIs, asIs};
    }
    rowsOf(at);
    const MergeKey rotated = smallestOverTurns().value_or(asIs);
    MergeKey mirrored = rotated;
    // The mirror image, then its rotations. Only of an assembly without a
    // mirrored piece (a solve gives no other): Assembly::transform takes
    // the twin of a mirrored piece for mirrored too.
    if (mirror != nullptr && !anyMirrored(at)) {
      Assembly image = placedFirst(a);
      if (image.transform(mirrorTurn, puzzle, problem, mirror.get()) &&
          !anyMirrored(image.getPlacements()) && image.validSolution(problem)) {
        rowsOf(image.getPlacements());
        if (const std::optional<MergeKey> f = smallestOverTurns(); f && *f < mirrored) {
          mirrored = *f;
        }
      }
    }
    return {asIs, rotated, mirrored};
  }

  // ---- the pieces' forms, turn by turn ----

  // The pieces whose rows are in `rows`, under each rotation: into `out`
  // from `first` on. A rotation one of the pieces cannot take gives none.
  void formsOfRows(std::size_t first, PieceForms& out) const {
    for (std::size_t k = 0; k < turns.size(); k++) {
      TurnedPieces turnedPieces;
      turnedPieces.unplaced.assign(partFirst.size(), 0);
      bool ok = true;
      for (unsigned int p = 0; p < pieces && ok; p++) {
        if (rows[p] == kNoRow) {
          turnedPieces.unplaced[partOf[p]]++;
          continue;
        }
        const Image& image = images[std::size_t{rows[p]} * turns.size() + k];
        ok = image.ok;
        if (ok) {
          turnedPieces.placed.push_back(PieceForm{p, partOf[p], image.form});
        }
      }
      if (ok) {
        out[first + k] = std::move(turnedPieces);
      }
    }
  }

  [[nodiscard]] PieceForms pieceForms(const Assembly& a) {
    PieceForms out(turns.size() * (mirror != nullptr ? 2 : 1));
    const std::vector<Placement>& at = a.getPlacements();
    if (at.size() != pieces) {
      return out;
    }
    // a placement no piece can take is told by its numbers: no form
    for (unsigned int p = 0; p < pieces; p++) {
      if (at[p].transformation == kUnplacedTrans) {
        continue;
      }
      const Turned* e = turned.of(shapeOf[p], at[p].transformation);
      if (e == nullptr || !e->ok) {
        return out;
      }
    }
    rowsOf(at);
    formsOfRows(0, out);
    // the mirror image and its rotations, where assemblyKeys takes them
    if (mirror != nullptr && !anyMirrored(at)) {
      Assembly image = placedFirst(a);
      if (image.transform(mirrorTurn, puzzle, problem, mirror.get()) &&
          !anyMirrored(image.getPlacements()) && image.validSolution(problem)) {
        rowsOf(image.getPlacements());
        formsOfRows(turns.size(), out);
      }
    }
    return out;
  }

  [[nodiscard]] std::vector<SolutionTurn> turnList() const {
    std::vector<SolutionTurn> out;
    out.reserve(turns.size() * (mirror != nullptr ? 2 : 1));
    for (const unsigned char t : turns) {
      out.push_back(SolutionTurn{t, false});
    }
    if (mirror != nullptr) {
      const Symmetries& sym = puzzle.getGridType().getSymmetries();
      for (const unsigned char t : turns) {
        out.push_back(SolutionTurn{t == 0 ? mirrorTurn : sym.transAdd(mirrorTurn, t), true});
      }
    }
    return out;
  }

  // ---- sliding and stacking puzzles ----

  // What a piece of the path is told by at one place: its form there, or
  // its numbers where it names no piece of the problem or no orientation
  // the piece can take.
  void feedAt(MergeHasher& h, unsigned int piece, unsigned int orient, int x, int y, int z) {
    const Turned* e = piece < pieces ? turned.of(shapeOf[piece], orient) : nullptr;
    if (e != nullptr && e->ok) {
      feedPlaced(h, *e, x, y, z);
    } else {
      feedRaw(h, orient, x, y, z);
    }
  }

  // One node of the tree, then the tree of the pieces taken away and the
  // tree of those that stay. A tree is at most kMaxSeparationDepth deep
  // (the reader and the take-apart hold it to that).
  // NOLINTNEXTLINE(misc-no-recursion): bounded by kMaxSeparationDepth
  void feedNode(MergeHasher& h, const Separation& node, const Assembly& start) {
    const std::vector<unsigned int>& names = node.getPieces();
    // the node's pieces in the order of their numbers
    order.resize(names.size());
    for (unsigned int i = 0; i < names.size(); i++) {
      order[i] = i;
    }
    const auto numberOf = [this](unsigned int name) -> std::uint64_t {
      return name < pieces ? number[name] : std::uint64_t{pieces} + name;
    };
    std::sort(order.begin(), order.end(), [&](unsigned int a, unsigned int b) {
      return std::pair(numberOf(names[a]), a) < std::pair(numberOf(names[b]), b);
    });
    h.u64(names.size());
    for (const unsigned int i : order) {
      h.u64(numberOf(names[i]));
    }
    h.u64(node.getNumStates());
    for (unsigned int k = 0; k < node.getNumStates(); k++) {
      const State& st = node.getState(k);
      for (const unsigned int i : order) {
        const unsigned int name = names[i];
        // a state without orientations (a file without <dt>) leaves each
        // piece as the start has it
        unsigned int orient = 0;
        if (st.hasOrientations()) {
          orient = st.getOrient(i);
        } else if (name < start.placementCount() && start.isPlaced(name)) {
          orient = start.getTransformation(name);
        }
        feedAt(h, name, orient, st.getX(i), st.getY(i), st.getZ(i));
      }
      if (st.isRotationArrival()) {
        const unsigned int turnedPiece = st.getRotPiece();
        h.u64(1);
        h.u64(turnedPiece < names.size() ? numberOf(names[turnedPiece])
                                         : std::uint64_t{pieces} + turnedPiece);
        h.i64(st.getRotPivotX());
        h.i64(st.getRotPivotY());
        h.i64(st.getRotPivotZ());
        h.u64(st.getRotAxis());
        h.u64(st.getRotSense());
      } else {
        h.u64(0);
      }
    }
    for (const Separation* branch : {node.getRemoved(), node.getLeft()}) {
      h.u64(branch != nullptr ? 1 : 0);
      if (branch != nullptr) {
        feedNode(h, *branch, start);
      }
    }
  }

  [[nodiscard]] MergeKey pathKey(const Solution& solution) {
    const Assembly& start = solution.getAssembly();
    const std::vector<Placement>& at = start.getPlacements();
    MergeHasher h;
    h.u64(kPathTag);
    // The pieces of a part numbered by where they start (they are
    // interchangeable: two of one shape changing names in the start and in
    // every move make the same solution); pieces that are not the
    // problem's keep their names.
    number.resize(pieces);
    if (at.size() == pieces) {
      own.resize(pieces);
      for (unsigned int p = 0; p < pieces; p++) {
        const Placement& pl = at[p];
        if (pl.transformation == kUnplacedTrans) {
          own[p] = kUnplacedForm;
          continue;
        }
        const Turned* e = turned.of(shapeOf[p], pl.transformation);
        own[p] = e != nullptr && e->ok
                     ? placedForm(*e, pl.xpos, pl.ypos, pl.zpos)
                     : rawForm(pl.transformation, pl.xpos, pl.ypos, pl.zpos);
      }
      order.resize(pieces);
      for (unsigned int p = 0; p < pieces; p++) {
        order[p] = p;
      }
      for (unsigned int i = 0; i < partFirst.size(); i++) {
        const auto first = order.begin() + partFirst[i];
        std::sort(first, first + problem.getPartMaximum(i), [this](unsigned int a, unsigned int b) {
          return std::pair(own[a], a) < std::pair(own[b], b);
        });
      }
      for (unsigned int n = 0; n < pieces; n++) {
        number[order[n]] = n;
        h.u64(own[order[n]].hi);
        h.u64(own[order[n]].lo);
      }
    } else {
      for (unsigned int p = 0; p < pieces; p++) {
        number[p] = p;
      }
      h.u64(at.size());
      for (const Placement& pl : at) {
        feedRaw(h, pl.transformation, pl.xpos, pl.ypos, pl.zpos);
      }
    }
    if (const Separation* path = solution.getDisassembly()) {
      h.u64(2);
      feedNode(h, *path, start);
    } else if (const SeparationInfo* info = solution.getSeparationInfo()) {
      // the moves were dropped: their counts are all that is left of them
      h.u64(1);
      h.u64(info->getValues().size());
      for (const unsigned int v : info->getValues()) {
        h.u64(v);
      }
      for (const unsigned int v : info->getRotValues()) {
        h.u64(v);
      }
    } else {
      h.u64(0);
    }
    return h.value();
  }

  // ---- whether a solution fits ----

  [[nodiscard]] bool fits(const Solution& solution) {
    const std::vector<Placement>& at = solution.getAssembly().getPlacements();
    if (at.size() != pieces) {
      return false;
    }
    // a disc is placed by the drawing of the rods, on no cells
    if (stacking) {
      return true;
    }
    if (!problem.resultValid()) {
      return false;
    }
    const Voxel& result = problem.resultShape(puzzle);
    if (stamp.size() != result.getXYZ()) {
      stamp.assign(result.getXYZ(), 0);
      generation = 0;
      mustFill = result.countState(Voxel::kFilled);
    }
    if (++generation == 0) {
      std::fill(stamp.begin(), stamp.end(), 0);
      generation = 1;
    }
    const std::array<int, 3> size{asInt(result.getX()), asInt(result.getY()),
                                  asInt(result.getZ())};
    unsigned int filled = 0;
    for (unsigned int i = 0; i < partFirst.size(); i++) {
      unsigned int placed = 0;
      for (unsigned int j = 0; j < problem.getPartMaximum(i); j++) {
        const Placement& pl = at[partFirst[i] + j];
        if (pl.transformation == kUnplacedTrans) {
          continue;
        }
        placed++;
        const Turned* e = turned.of(problem.getShapeIdOfPart(i), pl.transformation);
        if (e == nullptr || !e->ok) {
          return false;
        }
        for (const std::array<int, 3>& off : e->offsets) {
          const std::array<std::int64_t, 3> c{std::int64_t{pl.xpos} + off[0],
                                              std::int64_t{pl.ypos} + off[1],
                                              std::int64_t{pl.zpos} + off[2]};
          if (c[0] < 0 || c[1] < 0 || c[2] < 0 || c[0] >= size[0] || c[1] >= size[1] ||
              c[2] >= size[2]) {
            return false;
          }
          const unsigned int cell =
              result.getIndex(static_cast<unsigned int>(c[0]), static_cast<unsigned int>(c[1]),
                              static_cast<unsigned int>(c[2]));
          const int state = result.getState(cell);
          if (state == Voxel::kEmpty || stamp[cell] == generation) {
            return false;
          }
          stamp[cell] = generation;
          filled += state == Voxel::kFilled ? 1U : 0U;
        }
      }
      if (placed < problem.getPartMinimum(i)) {
        return false;
      }
    }
    // a sliding board's cells are free to stay empty
    return sliding || filled == mustFill;
  }

  const Puzzle& puzzle;
  const Problem& problem;
  TurnedShapes turned;
  bool sliding;
  bool stacking;
  // The grid's rotations: a transformation at or past it mirrors.
  unsigned int plainTurns;
  unsigned int pieces = 0;
  std::vector<unsigned int> partOf;     // of each piece
  std::vector<unsigned int> shapeOf;    // of each piece
  std::vector<unsigned int> partFirst;  // the first piece of each part
  SolutionSymmetry symmetry;
  // The result's own rotations, the identity first; and one of its
  // mirrors, with the pieces' twins, when mirror images are one solution.
  std::vector<unsigned char> turns;
  unsigned char mirrorTurn = 0;
  std::unique_ptr<MirrorInfo> mirror;
  std::unordered_map<PlacedAt, std::uint32_t, PlacedHash> rowOf;
  std::vector<Image> images;  // rowOf's row * turns.size() + the turn
  // kept from one solution to the next
  std::vector<std::uint32_t> rows;
  std::vector<MergeKey> own;
  std::vector<MergeKey> sorted;
  std::vector<unsigned int> order;
  std::vector<unsigned int> number;
  // the result's cells a piece of the solution in hand lies on
  std::vector<std::uint32_t> stamp;
  std::uint32_t generation = 0;
  unsigned int mustFill = 0;
};

SolutionKeyer::SolutionKeyer(const Puzzle& puzzle, const Problem& problem,
                             SolutionSymmetry symmetry)
    : impl_(std::make_unique<Impl>(puzzle, problem, symmetry)) {}

SolutionKeyer::~SolutionKeyer() = default;

MergeKey SolutionKeyer::key(const Solution& solution) { return keys(solution).back(); }

std::array<MergeKey, 3> SolutionKeyer::keys(const Solution& solution) {
  if (impl_->sliding || impl_->stacking) {
    const MergeKey path = impl_->pathKey(solution);
    return {path, path, path};
  }
  return impl_->assemblyKeys(solution.getAssembly());
}

bool SolutionKeyer::fits(const Solution& solution) { return impl_->fits(solution); }

SolutionSymmetry SolutionKeyer::symmetry() const { return impl_->symmetry; }

std::vector<SolutionTurn> SolutionKeyer::turns() const { return impl_->turnList(); }

PieceForms SolutionKeyer::pieceForms(const Solution& solution) {
  return impl_->pieceForms(solution.getAssembly());
}

std::vector<MergeKey> solutionKeys(const Puzzle& puzzle, const Problem& problem,
                                   SolutionSymmetry symmetry) {
  SolutionKeyer keyer(puzzle, problem, symmetry);
  std::vector<MergeKey> keys;
  keys.reserve(problem.getNumberOfSavedSolutions());
  for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
    keys.push_back(keyer.key(problem.getSavedSolution(s)));
  }
  return keys;
}

namespace {

// `said`, less what the solutions of one list, or of two lists together
// (`b`), bear out: a symmetry under which fewer of them differ than
// without it takes two solutions for one that a solve kept apart. Both
// lists' keys must be real as far as `said` goes (SavedSolutionKeys::stored).
SolutionSymmetry borneOut(SolutionSymmetry said, const SavedSolutionKeys& a,
                          const SavedSolutionKeys* b) {
  if (!said.rotations) {
    return {};
  }
  const auto differ = [&](std::size_t level) {
    std::vector<MergeKey> all = a.keys[level];
    if (b != nullptr) {
      all.insert(all.end(), b->keys[level].begin(), b->keys[level].end());
    }
    std::sort(all.begin(), all.end());
    return static_cast<std::size_t>(std::unique(all.begin(), all.end()) - all.begin());
  };
  const std::size_t turned = differ(1);
  if (turned < differ(0)) {
    return {};
  }
  if (said.mirrors && differ(2) < turned) {
    said.mirrors = false;
  }
  return said;
}

}  // namespace

SavedSolutionKeys savedSolutionKeys(const Puzzle& puzzle, const Problem& problem) {
  SolutionKeyer keyer(puzzle, problem, solutionSymmetry(puzzle, problem));
  SavedSolutionKeys out;
  const unsigned int n = problem.getNumberOfSavedSolutions();
  for (std::vector<MergeKey>& level : out.keys) {
    level.reserve(n);
  }
  for (unsigned int s = 0; s < n; s++) {
    const Solution& solution = problem.getSavedSolution(s);
    const std::array<MergeKey, 3> keys = keyer.keys(solution);
    for (std::size_t level = 0; level < keys.size(); level++) {
      out.keys[level].push_back(keys[level]);
    }
    out.stale += keyer.fits(solution) ? 0 : 1;
  }
  out.stored = keyer.symmetry();
  out.symmetry = borneOut(out.stored, out, nullptr);
  return out;
}

SolutionSymmetry commonSymmetry(const SavedSolutionKeys& a, const SavedSolutionKeys& b) {
  // (a level both problems' settings have is real in both lists' keys)
  return borneOut(commonSymmetry(a.stored, b.stored), a, &b);
}

std::vector<MergeKey> solutionKeys(const Puzzle& puzzle, const Problem& problem) {
  const SavedSolutionKeys saved = savedSolutionKeys(puzzle, problem);
  return saved.under(saved.symmetry);
}

// ---- solutions under other hotspots ------------------------------------------------

struct SolutionRebaser::Impl {
  Impl(const Puzzle& f, const Problem& fp, const Puzzle& t, const Problem& tp)
      : from(f), to(t), toGrid(t.getGridType()) {
    alike = f.getGridType() == t.getGridType() &&
            fp.getNumberOfParts() == tp.getNumberOfParts();
    for (unsigned int i = 0; alike && i < fp.getNumberOfParts(); i++) {
      alike = fp.getPartMaximum(i) == tp.getPartMaximum(i);
    }
    if (!alike) {
      return;
    }
    for (unsigned int i = 0; i < fp.getNumberOfParts(); i++) {
      const unsigned int a = fp.getShapeIdOfPart(i);
      const unsigned int b = tp.getShapeIdOfPart(i);
      for (unsigned int j = 0; j < fp.getPartMaximum(i); j++) {
        shapeFrom.push_back(a);
        shapeTo.push_back(b);
      }
      moved = moved || placedBy(f.getShape(a), stacking::isStacking(f)) !=
                           placedBy(t.getShape(b), stacking::isStacking(t));
    }
  }

  // How far the place of `piece` in orientation `orient` moves; none when
  // the piece turned so is not the same in both puzzles.
  [[nodiscard]] std::optional<std::array<int, 3>> shift(unsigned int piece, unsigned int orient) {
    if (piece >= shapeFrom.size()) {
      return std::nullopt;
    }
    const Turned* a = from.of(shapeFrom[piece], orient);
    const Turned* b = to.of(shapeTo[piece], orient);
    if (a == nullptr || b == nullptr || !a->ok || !b->ok || a->look != b->look ||
        a->cells != b->cells) {
      return std::nullopt;
    }
    // the box's low corner stays where it is: p + a.anchor == p' + b.anchor
    return std::array<int, 3>{a->anchor[0] - b->anchor[0], a->anchor[1] - b->anchor[1],
                              a->anchor[2] - b->anchor[2]};
  }

  // NOLINTNEXTLINE(misc-no-recursion): bounded by kMaxSeparationDepth
  [[nodiscard]] std::unique_ptr<Separation> node(const Separation& n, const Assembly& start) {
    ClonePtr<Separation> removed;
    ClonePtr<Separation> left;
    if (n.getRemoved() != nullptr) {
      std::unique_ptr<Separation> r = node(*n.getRemoved(), start);
      if (r == nullptr) {
        return nullptr;
      }
      removed.reset(std::move(r));
    }
    if (n.getLeft() != nullptr) {
      std::unique_ptr<Separation> l = node(*n.getLeft(), start);
      if (l == nullptr) {
        return nullptr;
      }
      left.reset(std::move(l));
    }
    const std::vector<unsigned int>& names = n.getPieces();
    auto out = std::make_unique<Separation>(std::move(removed), std::move(left), names);
    for (unsigned int k = 0; k < n.getNumStates(); k++) {
      State st = n.getState(k);
      for (unsigned int i = 0; i < names.size(); i++) {
        const unsigned int name = names[i];
        unsigned int orient = 0;
        if (st.hasOrientations()) {
          orient = st.getOrient(i);
        } else if (name < start.placementCount() && start.isPlaced(name)) {
          orient = start.getTransformation(name);
        }
        const std::optional<std::array<int, 3>> d = shift(name, orient);
        if (!d) {
          return nullptr;
        }
        // (the place alone: the orientation and a rotation's pivot stay)
        st.set(i, st.getX(i) + (*d)[0], st.getY(i) + (*d)[1], st.getZ(i) + (*d)[2]);
      }
      out->appendState(std::move(st));
    }
    return out;
  }

  [[nodiscard]] std::optional<Solution> rebased(const Solution& solution) {
    const Assembly& start = solution.getAssembly();
    const std::vector<Placement>& at = start.getPlacements();
    if (!alike || at.size() != shapeFrom.size()) {
      return std::nullopt;
    }
    Assembly placed(toGrid);
    for (unsigned int p = 0; p < at.size(); p++) {
      const Placement& pl = at[p];
      if (pl.transformation == kUnplacedTrans) {
        placed.addNonPlacement();
        continue;
      }
      const std::optional<std::array<int, 3>> d = shift(p, pl.transformation);
      if (!d) {
        return std::nullopt;
      }
      placed.addRawPlacement(Placement{pl.transformation, pl.xpos + (*d)[0], pl.ypos + (*d)[1],
                                       pl.zpos + (*d)[2]});
    }
    Solution out = solution;
    if (const Separation* tree = solution.getDisassembly()) {
      std::unique_ptr<Separation> path = node(*tree, start);
      if (path == nullptr) {
        return std::nullopt;
      }
      out.setDisassembly(std::move(*path));
    }
    out.getAssembly() = std::move(placed);
    return out;
  }

  TurnedShapes from;
  TurnedShapes to;
  GridType toGrid;
  // The problems have the same parts with the same most pieces.
  bool alike = false;
  // A part's shape has another hotspot in the other puzzle.
  bool moved = false;
  std::vector<unsigned int> shapeFrom;  // of each piece
  std::vector<unsigned int> shapeTo;
};

SolutionRebaser::SolutionRebaser(const Puzzle& from, const Problem& fromProblem, const Puzzle& to,
                                 const Problem& toProblem)
    : impl_(std::make_unique<Impl>(from, fromProblem, to, toProblem)) {}

SolutionRebaser::~SolutionRebaser() = default;

bool SolutionRebaser::needed() const { return !impl_->alike || impl_->moved; }

std::optional<Solution> SolutionRebaser::rebased(const Solution& solution) {
  return impl_->rebased(solution);
}

}  // namespace sl::app
