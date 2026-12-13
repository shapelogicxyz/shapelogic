// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from voxel_c::getMeshInternal, getDrawingMesh, getWireframeMesh
// and getFlatMesh (src/lib/voxel.cpp), voxel_2_c::getDrawingMesh and
// getWireframeMesh (src/lib/voxel_2_mesh.cpp), and getSTLMesh of voxel_c,
// voxel_0_c and voxel_2_c.
#include "shapelogic/mesh/voxel_mesh.h"

#include "shapelogic/base/assert.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/grid_traits.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/mesh/cube_mesh.h"
#include "shapelogic/mesh/grid_geometry.h"
#include "shapelogic/mesh/mink_mesh.h"
#include "shapelogic/mesh/modifiers.h"
#include "shapelogic/mesh/uniform_mesh.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace sl::mesh {

namespace {

// The drawing style's bevel and gap, in cell units (getDrawingMesh's).
constexpr double kDrawBevel = 0.03;
constexpr double kDrawOffset = 0.005;

// A face's normal is not a number (a view leaves the face out): as
// Polyhedron::faceNormal works it out, from its first three corners.
// The mesh's corners may differ from these in the sign of a zero only
// (VertexList keeps the first one met), which changes no length.
bool normalIsNan(const Vec3& c0, const Vec3& c1, const Vec3& c2) {
  Vec3 n = (c1 - c0).cross(c2 - c0);
  n.normalize();
  return std::isnan(n.x) || std::isnan(n.y) || std::isnan(n.z);
}

// A box grown corner by corner.
class BoxGrower {
 public:
  void add(const Vec3& p) {
    if (!box_) {
      box_ = MeshBox{{p.x, p.y, p.z}, {p.x, p.y, p.z}};
      return;
    }
    const std::array<float, 3> q{p.x, p.y, p.z};
    for (std::size_t i = 0; i < 3; i++) {
      box_->lo[i] = std::fmin(box_->lo[i], q[i]);
      box_->hi[i] = std::fmax(box_->hi[i], q[i]);
    }
  }

  // The corners of a face from connectionFace (x, y, z each), unless it
  // has no normal.
  void addFace(const std::vector<float>& c) {
    if (c.size() < 9 || normalIsNan({c[0], c[1], c[2]}, {c[3], c[4], c[5]}, {c[6], c[7], c[8]})) {
      return;
    }
    for (std::size_t i = 0; i + 2 < c.size(); i += 3) {
      add({c[i], c[i + 1], c[i + 2]});
    }
  }

  [[nodiscard]] const std::optional<MeshBox>& box() const { return box_; }

 private:
  std::optional<MeshBox> box_;
};

// The box around a mesh's drawn faces (drawingBox's rule).
std::optional<MeshBox> polyhedronBox(const Polyhedron& poly) {
  BoxGrower box;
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
      box.add(poly.dstPos(e));
      e = poly.he(e).next;
    } while (e != sentinel);
  }
  return box.box();
}

// A face through the corners in `c` (3 or 4 of them), or kNone when
// there are none. `corners` is room for the vertex numbers, kept by the
// caller so that a face costs no allocation.
int addCornerFace(Polyhedron& poly, VertexList& vl, const std::vector<float>& c,
                  std::vector<int>& corners) {
  if (c.empty()) {
    return kNone;
  }
  // three or four corners on the original's grids; the new grids' faces
  // have up to six
  SL_ASSERT(c.size() >= 9 && c.size() % 3 == 0);
  corners.clear();
  for (std::size_t i = 0; i < c.size(); i += 3) {
    corners.push_back(vl.get(c[i], c[i + 1], c[i + 2]));
  }
  return poly.addFace(corners);
}

}  // namespace

std::size_t cellMeshRoom(const Voxel& v, double bevel, double offset, bool fast) {
  const bool own = bevel >= 1e-5 || offset >= 1e-5;
  // Without `fast`, a cell with bevels or a gap has faces of its own
  // whatever its neighbors; else only a cell with an empty neighbor has
  // any. Counting all the cells there made room for the inside of a solid
  // too: a 64-cube's drawing mesh reserved 256 MiB for its 10 MB of corners.
  std::size_t cells = 0;
  if (!fast && own) {
    cells = v.countState(Voxel::kFilled) + v.countState(Voxel::kVariable);
  } else {
    for (unsigned int z = 0; z < v.getZ(); z++) {
      for (unsigned int y = 0; y < v.getY(); y++) {
        for (unsigned int x = 0; x < v.getX(); x++) {
          if (v.isEmpty(x, y, z)) {
            continue;
          }
          int nx = 0;
          int ny = 0;
          int nz = 0;
          for (unsigned int n = 0; v.getNeighbor(n, 0, asInt(x), asInt(y), asInt(z), &nx, &ny, &nz);
               n++) {
            if (v.isEmpty2(nx, ny, nz)) {
              cells++;
              break;
            }
          }
        }
      }
    }
  }
  // A cube with bevels or a gap has 24 corners of its own; plain cells
  // share theirs with their neighbors. Only room made ahead: the count
  // need not be right.
  return own ? 24 * cells : 2 * cells;
}

Polyhedron cellMesh(const Voxel& v, double bevel, double offset, bool fast) {
  Polyhedron res;
  // too small a bevel or gap is none
  if (bevel < 1e-5) {
    bevel = 0;
  }
  if (offset < 1e-5) {
    offset = 0;
  }
  {
    VertexList vl(res, cellMeshRoom(v, bevel, offset, fast));
    std::vector<float> faceCorners;
    std::vector<float> faceCorners2;
    std::vector<int> cornerIds;

    for (unsigned int z = 0; z < v.getZ(); z++) {
      for (unsigned int y = 0; y < v.getY(); y++) {
        for (unsigned int x = 0; x < v.getX(); x++) {
          if (v.isEmpty(x, y, z)) {
            continue;
          }
          const int ix = asInt(x);
          const int iy = asInt(y);
          const int iz = asInt(z);
          int nx = 0;
          int ny = 0;
          int nz = 0;

          // the fast mesh skips cells without an empty neighbor
          if (fast) {
            bool hasEmptyN = false;
            for (unsigned int n = 0; v.getNeighbor(n, 0, ix, iy, iz, &nx, &ny, &nz); n++) {
              if (v.isEmpty2(nx, ny, nz)) {
                hasEmptyN = true;
                break;
              }
            }
            if (!hasEmptyN) {
              continue;
            }
          }

          const std::uint32_t type = ((x + y + z) & 1) == 0 ? kFaceColorLight : 0;
          const std::uint32_t idx = v.getIndex(x, y, z);
          const auto color = static_cast<std::uint8_t>(v.getColor(x, y, z));

          // the bevel faces along the cell's edges and corners
          if (bevel > 0) {
            int n = 1;
            do {
              faceCorners.clear();
              connectionFace(v, ix, iy, iz, -n, bevel, offset, faceCorners);
              const int f = addCornerFace(res, vl, faceCorners, cornerIds);
              n++;
              if (f != kNone) {
                Face& ff = res.face(f);
                ff.flags = kFaceWireframe | type | kFaceBevel;
                ff.voxel = idx;
                ff.voxelFace = -1;
                ff.color = color;
              }
            } while (!faceCorners.empty());
          }

          for (unsigned int n = 0; v.getNeighbor(n, 0, ix, iy, iz, &nx, &ny, &nz); n++) {
            if (v.isEmpty2(nx, ny, nz)) {
              // a face toward an empty neighbor
              faceCorners.clear();
              connectionFace(v, ix, iy, iz, asInt(n), bevel, offset, faceCorners);
              SL_ASSERT(!faceCorners.empty());
              const int f = addCornerFace(res, vl, faceCorners, cornerIds);
              Face& ff = res.face(f);
              ff.flags = type;
              if (v.isVariable(x, y, z)) {
                ff.flags |= kFaceVariableMark;
              }
              ff.voxel = idx;
              ff.voxelFace = asInt(n);
              ff.color = color;
            } else if (!fast && offset > 0 &&
                       (nx > ix || (nx == ix && ny > iy) || (nx == ix && ny == iy && nz > iz))) {
              // The gap to a filled neighbor (once per pair): a ring of
              // faces from this cell's face to the neighbor's face back.
              // Which neighbor this cell is of the neighbor:
              unsigned int n2 = 0;
              bool found = false;
              int mx = 0;
              int my = 0;
              int mz = 0;
              while (v.getNeighbor(n2, 0, nx, ny, nz, &mx, &my, &mz)) {
                if (mx == ix && my == iy && mz == iz) {
                  found = true;
                  break;
                }
                n2++;
              }
              SL_ASSERT(found);

              faceCorners.clear();
              connectionFace(v, ix, iy, iz, asInt(n), bevel, offset, faceCorners);
              faceCorners2.clear();
              connectionFace(v, nx, ny, nz, asInt(n2), bevel, offset, faceCorners2);

              SL_ASSERT(faceCorners.size() == faceCorners2.size());
              SL_ASSERT(faceCorners.size() % 3 == 0);

              const std::size_t corners = faceCorners.size() / 3;
              for (std::size_t i = 0; i < corners; i++) {
                const std::size_t f1c1 = 3 * i;
                const std::size_t f1c2 = 3 * ((i + 1) % corners);
                const std::size_t f2c1 = 3 * ((corners - i) % corners);
                const std::size_t f2c2 = 3 * ((corners - i + corners - 1) % corners);

                cornerIds.clear();
                cornerIds.push_back(
                    vl.get(faceCorners[f1c1], faceCorners[f1c1 + 1], faceCorners[f1c1 + 2]));
                cornerIds.push_back(
                    vl.get(faceCorners[f1c2], faceCorners[f1c2 + 1], faceCorners[f1c2 + 2]));
                cornerIds.push_back(
                    vl.get(faceCorners2[f2c2], faceCorners2[f2c2 + 1], faceCorners2[f2c2 + 2]));
                cornerIds.push_back(
                    vl.get(faceCorners2[f2c1], faceCorners2[f2c1 + 1], faceCorners2[f2c1 + 2]));
                const int f = res.addFace(cornerIds);
                Face& ff = res.face(f);
                ff.flags = kFaceWireframe | type | kFaceOffset;
                ff.voxel = idx;
                ff.voxelFace = -1;
                ff.color = color;
              }
            }
          }
        }
      }
    }
  }

  if (!fast) {
    res.finalize();
  }
  return res;
}

Polyhedron shapeMesh(const Voxel& v, MeshStyle style) {
  const GridMesher mesher = gridTraits(v.getGridType().getType()).mesher;
  if (mesher == GridMesher::Uniform) {
    // the new grids have no bevel tables: the uniform mesher draws every
    // style (the wire frame is the drawing's flagged strips); the plain
    // cells where it cannot
    UniformMeshOptions o;
    switch (style) {
      case MeshStyle::Drawing:
      case MeshStyle::Wireframe:
      case MeshStyle::Uniform:
        o.bevel = kUniformBevel;
        o.offset = kUniformOffset;
        break;
      case MeshStyle::Flat:
        break;
      case MeshStyle::Stl:
        o.bevel = 0.05;
        o.offset = 0.02;
        break;
    }
    Result<Polyhedron> p = uniformMesh(v, o);
    if (p) {
      return std::move(*p);
    }
    return cellMesh(v, 0, 0, false);
  }
  if (mesher == GridMesher::Spheres) {
    if (style == MeshStyle::Flat) {
      return cellMesh(v, 0, 0, false);
    }
    if (style == MeshStyle::Stl) {
      // sphere radius, connection radius, round, offset, recursion, inner
      // radius, hole diameter
      return sphereMesh(v, 0.5F, 0.7F, 1, 0.02F, 2, 0, 0, false);
    }
    // sphere radius, connection radius, round, offset, recursion, inner
    // radius, hole diameter
    return sphereMesh(v, 0.5F, 0.7F, 1, 0.01F, 1, 0, 0, true);
  }
  switch (style) {
    case MeshStyle::Drawing:
      return cellMesh(v, kDrawBevel, kDrawOffset, true);
    case MeshStyle::Wireframe: {
      Polyhedron p = cellMesh(v, kDrawBevel, kDrawOffset, false);
      fillPolyhedronHoles(p, true);
      return p;
    }
    case MeshStyle::Flat:
      return cellMesh(v, 0, 0, false);
    case MeshStyle::Stl: {
      // the defaults in cell units: gap 0.02, bevel 0.05, with the interior
      // chamfers. A draw path must not fail: where the mesher does, the
      // flat mesh of the edge-line style is shown (the original also said
      // why on stderr).
      Result<Polyhedron> p = fail(Errc::Unsupported, "grid without a chamfer mesher");
      switch (mesher) {
        case GridMesher::Cubes:
          p = cubePolyhedron(v, 0.02, 0.05, true);
          break;
        case GridMesher::Minkowski:
          p = minkPolyhedron(v, 0.02, 0.05, true);
          break;
        // drawn above
        case GridMesher::Spheres:
        case GridMesher::Uniform: break;
      }
      if (p) {
        return std::move(*p);
      }
      return cellMesh(v, 0, 0, false);
    }
    case MeshStyle::Uniform: {
      // every edge bevelled to one width, with the gap; the drawing mesh
      // where the mesher cannot handle the cells
      UniformMeshOptions o;
      o.bevel = kUniformBevel;
      o.offset = kUniformOffset;
      Result<Polyhedron> p = uniformMesh(v, o);
      if (p) {
        return std::move(*p);
      }
      return cellMesh(v, kDrawBevel, kDrawOffset, true);
    }
  }
  SL_ASSERT_MSG(false, "unknown mesh style");
  return {};
}

std::optional<MeshBox> drawingBox(const Voxel& v) {
  const GridMesher mesher = gridTraits(v.getGridType().getType()).mesher;
  if (mesher == GridMesher::Spheres || mesher == GridMesher::Uniform) {
    return polyhedronBox(shapeMesh(v, MeshStyle::Drawing));
  }
  // The faces of cellMesh(v, kDrawBevel, kDrawOffset, true), corner for
  // corner: of each cell with an empty neighbor its bevel faces and the
  // faces toward its empty neighbors. A face's corners come from
  // connectionFace as the mesh's do, so the box is the mesh's.
  BoxGrower box;
  std::vector<float> corners;
  for (unsigned int z = 0; z < v.getZ(); z++) {
    for (unsigned int y = 0; y < v.getY(); y++) {
      for (unsigned int x = 0; x < v.getX(); x++) {
        if (v.isEmpty(x, y, z)) {
          continue;
        }
        const int ix = asInt(x);
        const int iy = asInt(y);
        const int iz = asInt(z);
        int nx = 0;
        int ny = 0;
        int nz = 0;
        bool hasEmptyN = false;
        for (unsigned int n = 0; v.getNeighbor(n, 0, ix, iy, iz, &nx, &ny, &nz); n++) {
          if (v.isEmpty2(nx, ny, nz)) {
            hasEmptyN = true;
            break;
          }
        }
        if (!hasEmptyN) {
          continue;
        }
        int n = 1;
        do {
          corners.clear();
          connectionFace(v, ix, iy, iz, -n, kDrawBevel, kDrawOffset, corners);
          box.addFace(corners);
          n++;
        } while (!corners.empty());
        for (unsigned int k = 0; v.getNeighbor(k, 0, ix, iy, iz, &nx, &ny, &nz); k++) {
          if (v.isEmpty2(nx, ny, nz)) {
            corners.clear();
            connectionFace(v, ix, iy, iz, asInt(k), kDrawBevel, kDrawOffset, corners);
            box.addFace(corners);
          }
        }
      }
    }
  }
  return box.box();
}

}  // namespace sl::mesh
