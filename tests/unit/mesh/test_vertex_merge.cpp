// SPDX-License-Identifier: GPL-3.0-or-later
// Vertex merging by hash (mesh/point_hash.h) against the std::map versions
// it replaced, kept here as the reference (docs/PLAN_FINISHED/
// SOLUTION-SELECT-SPEED-PLAN.md, stage 2): toDrawMesh's arrays byte for
// byte, and VertexList's numbering, for every shape of a fixture of each
// grid (web/tests/helpers/fixtures.ts's SWEEP) in every style.
// tests/unit/app/test_app_dump.cpp checks the polyhedra cellMesh makes
// with VertexList against the original's, vertex order included.

#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/mesh/draw_mesh.h"
#include "shapelogic/mesh/polyhedron.h"
#include "shapelogic/mesh/voxel_mesh.h"
#include "shapelogic/model/puzzle.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

using namespace sl;
using namespace sl::mesh;

namespace {

// toDrawMesh as it was, with its std::map of six floats.
DrawMesh referenceDrawMesh(const Polyhedron& poly, bool edgeLines) {
  DrawMesh m;
  std::map<std::array<float, 6>, std::uint32_t> seen;
  bool first = true;

  const auto add = [&](const Vec3& p, const Vec3& n) {
    const std::array<float, 6> key{p.x, p.y, p.z, n.x, n.y, n.z};
    const auto it = seen.find(key);
    if (it != seen.end()) {
      m.indices.push_back(it->second);
      return;
    }
    const auto i = static_cast<std::uint32_t>(m.positions.size() / 3);
    seen.emplace(key, i);
    m.indices.push_back(i);
    m.positions.insert(m.positions.end(), {p.x, p.y, p.z});
    m.normals.insert(m.normals.end(), {n.x, n.y, n.z});
    const float q[3] = {p.x, p.y, p.z};
    for (int c = 0; c < 3; c++) {
      if (first) {
        m.lo[c] = m.hi[c] = q[c];
      }
      m.lo[c] = std::min(m.lo[c], q[c]);
      m.hi[c] = std::max(m.hi[c], q[c]);
    }
    first = false;
  };

  std::uint32_t polygon = 0;
  for (int i = 0; i < poly.numFaces(); i++) {
    const int f = poly.faceAt(i);
    const Face& face = poly.face(f);
    if (face.hole) {
      continue;
    }
    Vec3 n = poly.faceNormal(f);
    if ((face.flags & kFaceInside) != 0) {
      n = -n;
    }
    if (std::isnan(n.x) || std::isnan(n.y) || std::isnan(n.z)) {
      continue;
    }
    int e = face.edge;
    const int sentinel = e;
    e = poly.he(e).next;
    const Vec3 start = poly.dstPos(e);
    e = poly.he(e).next;
    do {
      add(start, n);
      add(poly.dstPos(e), n);
      e = poly.he(e).next;
      add(poly.dstPos(e), n);
      m.voxel.push_back(face.voxel);
      m.voxelFace.push_back(face.voxelFace);
      m.flags.push_back(face.flags);
      m.color.push_back(face.color);
      m.polygon.push_back(polygon);
    } while (e != sentinel);
    polygon++;
  }

  if (edgeLines) {
    for (int i = 0; i < poly.numHalfEdges(); i++) {
      const int h = poly.halfEdgeAt(i);
      const int tw = poly.he(h).twin;
      if (tw == kNone || poly.he(tw).index < i) {
        continue;
      }
      const Face& f1 = poly.face(poly.he(h).face);
      const Face& f2 = poly.face(poly.he(tw).face);
      if (f1.hole || f2.hole) {
        continue;
      }
      if (static_cast<double>(
              poly.faceNormal(poly.he(h).face).dot(poly.faceNormal(poly.he(tw).face))) > 0.99) {
        continue;
      }
      const Vec3& a = poly.dstPos(tw);
      const Vec3& b = poly.dstPos(h);
      m.edgeLines.insert(m.edgeLines.end(), {a.x, a.y, a.z, b.x, b.y, b.z});
    }
  }
  return m;
}

// VertexList as it was, with its std::map of Vec3.
class ReferenceVertexList {
 public:
  explicit ReferenceVertexList(Polyhedron& poly) : poly_(poly) {}
  int get(float x, float y, float z) {
    const Vec3 v(x, y, z);
    const auto it = known_.find(v);
    if (it != known_.end()) {
      return it->second;
    }
    const int idx = poly_.addVertex(v);
    known_.emplace(v, idx);
    return idx;
  }

 private:
  Polyhedron& poly_;
  std::map<Vec3, int> known_;
};

// A float's bits: -0.0 and 0.0 differ.
std::uint32_t bitsOf(float f) { return std::bit_cast<std::uint32_t>(f); }

// The vertices' positions in order, as bits.
std::vector<std::uint32_t> positions(const Polyhedron& p) {
  std::vector<std::uint32_t> out;
  out.reserve(3 * static_cast<std::size_t>(p.numVertices()));
  for (int v = 0; v < p.numVertices(); v++) {
    const Vec3& q = p.vertex(v).pos;
    out.insert(out.end(), {bitsOf(q.x), bitsOf(q.y), bitsOf(q.z)});
  }
  return out;
}

// Element for element, floats by their bits.
template <class T>
bool sameBytes(const std::vector<T>& a, const std::vector<T>& b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); i++) {
    if constexpr (std::is_same_v<T, float>) {
      if (bitsOf(a[i]) != bitsOf(b[i])) {
        return false;
      }
    } else if (a[i] != b[i]) {
      return false;
    }
  }
  return true;
}

void requireSameMesh(const DrawMesh& got, const DrawMesh& want) {
  CHECK(sameBytes(got.positions, want.positions));
  CHECK(sameBytes(got.normals, want.normals));
  CHECK(sameBytes(got.indices, want.indices));
  CHECK(sameBytes(got.voxel, want.voxel));
  CHECK(sameBytes(got.voxelFace, want.voxelFace));
  CHECK(sameBytes(got.flags, want.flags));
  CHECK(sameBytes(got.color, want.color));
  CHECK(sameBytes(got.polygon, want.polygon));
  CHECK(sameBytes(got.edgeLines, want.edgeLines));
  for (int c = 0; c < 3; c++) {
    CHECK(bitsOf(got.lo[c]) == bitsOf(want.lo[c]));
    CHECK(bitsOf(got.hi[c]) == bitsOf(want.hi[c]));
  }
}

// The same points through both vertex lists: each point of the mesh's
// faces in order, and again with its zeros as -0.0, give the same numbers,
// and the vertices the same bytes (the first sign met kept).
void requireSameNumbering(const Polyhedron& poly) {
  Polyhedron a;
  Polyhedron b;
  VertexList got(a);
  ReferenceVertexList want(b);
  const auto flip = [](float f) { return f == 0.0F ? -f : f; };
  // counted, not one assertion per point: the meshes have many
  std::size_t differ = 0;
  for (int i = 0; i < poly.numFaces(); i++) {
    const int f = poly.faceAt(i);
    int e = poly.face(f).edge;
    const int sentinel = e;
    do {
      const Vec3& p = poly.dstPos(e);
      differ += got.get(p.x, p.y, p.z) == want.get(p.x, p.y, p.z) ? 0 : 1;
      differ += got.get(flip(p.x), flip(p.y), flip(p.z)) ==
                        want.get(flip(p.x), flip(p.y), flip(p.z))
                    ? 0
                    : 1;
      e = poly.he(e).next;
    } while (e != sentinel);
  }
  CHECK(differ == 0);
  REQUIRE(a.numVertices() == b.numVertices());
  CHECK(sameBytes(positions(a), positions(b)));
}

// One fixture of each grid (SWEEP in web/tests/helpers/fixtures.ts).
constexpr std::array<const char*, 9> kOnePerGrid = {
    "CubeInCage.xmpuzzle",           "Bermuda.xmpuzzle",
    "BallRoom_solved.xmpuzzle",      "AugmentedSecondStellation.xmpuzzle",
    "FourPieceTetrahedron.xmpuzzle", "test_sliding_solver.xmpuzzle",
    "test_stacking_hanoi.xmpuzzle",  "new-grids/HexSlab.xmpuzzle",
    "new-grids/CairoSlab.xmpuzzle",
};

// Every style's mesh of every shape of those fixtures through both.
void compareStyles(std::initializer_list<MeshStyle> styles) {
  for (const char* name : kOnePerGrid) {
    INFO(name);
    Result<Puzzle> p = io::loadPuzzle(std::string("tests/data/puzzles/") + name);
    REQUIRE(p.has_value());
    REQUIRE(p->getNumberOfShapes() > 0);
    for (unsigned int s = 0; s < p->getNumberOfShapes(); s++) {
      INFO("shape " << s);
      for (const MeshStyle style : styles) {
        INFO("style " << static_cast<int>(style));
        const Polyhedron poly = shapeMesh(p->getShape(s), style);
        // shapeDrawMesh's call, and the other edge-line choice too
        for (const bool edgeLines : {style == MeshStyle::Flat, style != MeshStyle::Flat}) {
          requireSameMesh(toDrawMesh(poly, edgeLines), referenceDrawMesh(poly, edgeLines));
        }
        requireSameNumbering(poly);
      }
    }
  }
}

}  // namespace

TEST_CASE("vertex merge: -0.0 is 0.0, the first sign is kept, numbers in the order met",
          "[mesh]") {
  Polyhedron a;
  Polyhedron b;
  VertexList got(a, 4);
  ReferenceVertexList want(b);
  // more points than reserved, so the table grows; many repeats
  for (int round = 0; round < 3; round++) {
    for (int i = 0; i < 2000; i++) {
      const float x = round == 1 ? -0.0F : 0.0F;
      const auto y = static_cast<float>(i % 37) * 0.005F;
      const int row = i / 37;
      const float z = static_cast<float>(row) - 20.0F;
      CHECK(got.get(x, y == 0 ? -y : y, z) == want.get(x, y == 0 ? -y : y, z));
      CHECK(got.get(z, x, y) == want.get(z, x, y));
    }
  }
  CHECK(sameBytes(positions(a), positions(b)));
  // the signs met first
  Polyhedron c;
  VertexList vl(c);
  CHECK(vl.get(-0.0F, 0.0F, 1.0F) == 0);
  CHECK(vl.get(0.0F, -0.0F, 1.0F) == 0);
  CHECK(vl.get(0.0F, 0.0F, -1.0F) == 1);
  CHECK(std::signbit(c.vertex(0).pos.x));
  CHECK_FALSE(std::signbit(c.vertex(0).pos.y));
}

TEST_CASE("vertex merge: the hashed meshes are the std::map ones, drawing and flat, every grid",
          "[mesh]") {
  compareStyles({MeshStyle::Drawing, MeshStyle::Flat});
}

// About 15 s at -O0, most of it the STL meshes' Manifold work.
TEST_CASE("vertex merge: the hashed meshes are the std::map ones in the other styles too",
          "[mesh][slow]") {
  compareStyles({MeshStyle::Wireframe, MeshStyle::Stl, MeshStyle::Uniform});
}

// The room cellMesh makes ahead for its corners grows with the cells that
// have faces, not with a solid's inside (stage 8's audit: the drawing mesh
// of a solid 64-cube reserved 256 MiB of table for its 10 MB of corners).
TEST_CASE("cellMesh makes room for the corners of the cells it draws", "[mesh]") {
  constexpr unsigned int kSide = 40;
  const std::unique_ptr<Voxel> solid =
      GridType(GridKind::Bricks).makeVoxel(kSide, kSide, kSide, Voxel::kFilled);
  const std::size_t all = std::size_t{kSide} * kSide * kSide;
  const std::size_t outside = all - std::size_t{kSide - 2} * (kSide - 2) * (kSide - 2);
  // the drawing style (fast, bevels and a gap): the cells on the outside, 24 corners each
  CHECK(cellMeshRoom(*solid, 0.03, 0.005, true) == 24 * outside);
  // the flat style (no bevel, no gap): faces only toward empty neighbors
  CHECK(cellMeshRoom(*solid, 0, 0, false) == 2 * outside);
  // the wire frame (not fast, bevels): every cell has bevel faces
  CHECK(cellMeshRoom(*solid, 0.03, 0.005, false) == 24 * all);
  // a plate one cell thick: every cell is on the outside
  const std::unique_ptr<Voxel> plate = GridType(GridKind::Bricks).makeVoxel(7, 5, 1, Voxel::kFilled);
  CHECK(cellMeshRoom(*plate, 0.03, 0.005, true) == 24 * 35);
  // and the room is enough for the mesh it is made for
  CHECK(cellMesh(*plate, 0.03, 0.005, true).numVertices() <= static_cast<int>(24 * 35));
}
