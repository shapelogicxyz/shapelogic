// SPDX-License-Identifier: GPL-3.0-or-later
// The center by which the playback lines a turned piece up with its
// assembly orientation (app::drawingCenter, over mesh::drawingBox), against
// the mesh it was taken from until docs/PLAN_FINISHED/
// SOLUTION-SELECT-SPEED-PLAN.md's stage 3: meshCenter, kept here as the
// reference as playback.cpp had it (the middle of the box of the drawing
// mesh's faces that are drawn). Every shape of a fixture of each grid
// (web/tests/helpers/fixtures.ts's SWEEP), in every transformation it
// takes; the centers bit for bit, the boxes float for float.
// test_app_dump.cpp checks the poses of turned pieces against the
// original's.

#include "shapelogic/app/playback.h"
#include "shapelogic/grid/grid_traits.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/mesh/polyhedron.h"
#include "shapelogic/mesh/voxel_mesh.h"
#include "shapelogic/model/puzzle.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace sl;
using namespace sl::mesh;

namespace {

struct Reference {
  std::array<double, 3> lo{};
  std::array<double, 3> hi{};
  std::array<double, 3> center{};
};

// meshCenter as playback.cpp had it, with the box it took the middle of:
// the drawing mesh's faces but the holes, the inner faces and those
// without a normal.
std::optional<Reference> meshCenter(const Voxel& v) {
  const Polyhedron poly = shapeMesh(v, MeshStyle::Drawing);
  bool first = true;
  Reference r;
  for (int i = 0; i < poly.numFaces(); i++) {
    const int f = poly.faceAt(i);
    const Face& face = poly.face(f);
    if (face.hole || (face.flags & kFaceInside) != 0) {
      continue;
    }
    const Vec3 n = poly.faceNormal(f);
    if (std::isnan(n.x) || std::isnan(n.y) || std::isnan(n.z)) {
      continue;
    }
    int e = face.edge;
    const int sentinel = e;
    do {
      const Vec3& p = poly.dstPos(e);
      const std::array<double, 3> q{static_cast<double>(p.x), static_cast<double>(p.y),
                                    static_cast<double>(p.z)};
      if (first) {
        r.lo = r.hi = q;
        first = false;
      }
      for (std::size_t k = 0; k < 3; k++) {
        r.lo[k] = std::fmin(r.lo[k], q[k]);
        r.hi[k] = std::fmax(r.hi[k], q[k]);
      }
      e = poly.he(e).next;
    } while (e != sentinel);
  }
  if (first) {
    return std::nullopt;
  }
  for (std::size_t k = 0; k < 3; k++) {
    r.center[k] = (r.lo[k] + r.hi[k]) / 2;
  }
  return r;
}

bool sameBits(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  for (std::size_t k = 0; k < 3; k++) {
    if (std::bit_cast<std::uint64_t>(a[k]) != std::bit_cast<std::uint64_t>(b[k])) {
      return false;
    }
  }
  return true;
}

// One fixture of each grid (SWEEP in web/tests/helpers/fixtures.ts): the
// grids the cell mesher draws first, then the sphere and the new grids,
// whose box is their mesh's.
constexpr std::array<const char*, 9> kOnePerGrid = {
    "CubeInCage.xmpuzzle",           "test_sliding_solver.xmpuzzle",
    "test_stacking_hanoi.xmpuzzle",  "Bermuda.xmpuzzle",
    "AugmentedSecondStellation.xmpuzzle", "FourPieceTetrahedron.xmpuzzle",
    "BallRoom_solved.xmpuzzle",      "new-grids/HexSlab.xmpuzzle",
    "new-grids/CairoSlab.xmpuzzle",
};
constexpr std::size_t kCellMesherGrids = 6;

// Every shape of the first `files` fixtures in every transformation it
// takes: the playback's center bit for bit as meshCenter's, and with
// `boxes` drawingBox float for float as the box meshCenter took. Returns
// the number of turned shapes compared.
unsigned int compareCenters(std::size_t files, bool boxes) {
  unsigned int compared = 0;
  for (std::size_t i = 0; i < files; i++) {
    const char* name = kOnePerGrid.at(i);
    INFO(name);
    Result<Puzzle> p = io::loadPuzzle(std::string("tests/data/puzzles/") + name);
    REQUIRE(p.has_value());
    REQUIRE(p->getNumberOfShapes() > 0);
    const GridMesher mesher = gridTraits(p->getGridType().getType()).mesher;
    CHECK((i < kCellMesherGrids) ==
          (mesher == GridMesher::Cubes || mesher == GridMesher::Minkowski));
    const unsigned int turns = p->getGridType().getSymmetries().getNumTransformationsMirror();
    for (unsigned int s = 0; s < p->getNumberOfShapes(); s++) {
      for (unsigned int t = 0; t < turns; t++) {
        std::unique_ptr<Voxel> v = p->getShape(s).clone();
        if (!v->transform(t)) {
          continue;
        }
        INFO("shape " << s << " transformation " << t);
        const std::optional<Reference> want = meshCenter(*v);
        REQUIRE(want.has_value());
        const std::optional<std::array<double, 3>> c = app::drawingCenter(*v);
        REQUIRE(c.has_value());
        CHECK(sameBits(*c, want->center));
        if (boxes) {
          const std::optional<MeshBox> box = drawingBox(*v);
          REQUIRE(box.has_value());
          for (std::size_t k = 0; k < 3; k++) {
            CHECK(static_cast<double>(box->lo[k]) == want->lo[k]);
            CHECK(static_cast<double>(box->hi[k]) == want->hi[k]);
          }
        }
        compared++;
      }
    }
  }
  return compared;
}

}  // namespace

// The grids the cell mesher draws, whose center comes from the corners of
// its faces: bricks, sliding, stacking, prisms, rhombic, tetra-octa.
TEST_CASE("playback: a piece's center from its cells is its drawing mesh's on every turn",
          "[app][playback][mesh]") {
  CHECK(compareCenters(kCellMesherGrids, false) > 1500);
}

// Every grid with the boxes too; the sphere and the new grids' meshes take
// seconds at -O0 (their box is still the mesh's, a center being needed
// only by a turn, which only the cube grid's take-aparts make).
TEST_CASE("playback: the drawing box is the mesh's on every grid and turn",
          "[app][playback][mesh][slow]") {
  CHECK(compareCenters(kOnePerGrid.size(), true) > 2500);
}

TEST_CASE("playback: a shape without cells has no center", "[app][playback][mesh]") {
  for (const GridKind kind : {GridKind::Bricks, GridKind::Spheres, GridKind::Hexagonal}) {
    INFO(static_cast<int>(kind));
    const std::unique_ptr<Voxel> v = GridType(kind).makeVoxel(3, 3, 3);
    CHECK_FALSE(drawingBox(*v).has_value());
    CHECK_FALSE(app::drawingCenter(*v).has_value());
  }
}
