// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The meshes of a shape, as the original's 3D view drew them.
/// Ported from voxel_c::getMeshInternal, getDrawingMesh, getWireframeMesh
/// and getFlatMesh (src/lib/voxel.cpp) and from the sphere meshes of
/// src/lib/voxel_2_mesh.cpp, and getSTLMesh (voxel.cpp, voxel_0.cpp,
/// voxel_2_mesh.cpp: the view's "Draw pieces like STL export").

#include "shapelogic/mesh/polyhedron.h"

#include <array>
#include <cstddef>
#include <optional>

namespace sl {
class Voxel;
}

namespace sl::mesh {

/// Which mesh of a shape.
enum class MeshStyle : unsigned char {
  /// The view's normal one: cells with bevelled edges and a small gap
  /// between neighbors, only the cells on the surface (getDrawingMesh).
  /// Not closed: the faces are drawn as they are.
  Drawing,
  /// The same, closed, with the gap and bevel strips merged into the cell
  /// faces where they lie flat; the faces flagged kFaceWireframe are the
  /// wire frame (getWireframeMesh). Spheres: the drawing mesh.
  Wireframe,
  /// Plain cells without bevel or gap, closed (getFlatMesh): the view's
  /// "edges" style.
  Flat,
  /// The STL export's mesh at the view's own parameters (getSTLMesh: gap
  /// 0.02, bevel 0.05 with interior chamfers on the cube, prism, rhombic
  /// and tetra-octa grids; the sphere grid's balls at recursion 2), closed:
  /// the view's "Draw pieces like STL export". Where the mesher fails,
  /// the flat mesh.
  Stl,
  /// The uniform mesher's solid (uniform_mesh.h): the drawing mesh's
  /// bevel (0.03) and gap (0.005), but the chamfer of one width on every
  /// edge whatever its angle, concave edges too; neighboring cells are
  /// joined by flat strips, so a piece is one chamfered solid and only
  /// the checker shows its cells; closed. Spheres: the drawing mesh.
  /// Where the mesher fails, the drawing mesh.
  Uniform,
};

/// The mesh of a shape in its own coordinates (mesh units, see
/// grid_geometry.h). Each face carries its cell and side (what a click
/// picks), its color and its FaceFlag bits.
/// The uniform style's bevel and gap, in cell units: the drawing mesh's.
inline constexpr double kUniformBevel = 0.03;
inline constexpr double kUniformOffset = 0.005;
[[nodiscard]] Polyhedron shapeMesh(const Voxel& v, MeshStyle style);

/// The mesh of cells with bevel and gap (getMeshInternal): with `fast`
/// only the cells with an empty neighbor, no gap faces, not closed.
[[nodiscard]] Polyhedron cellMesh(const Voxel& v, double bevel, double offset, bool fast);

/// The corners cellMesh(v, bevel, offset, fast) makes room for before it
/// starts, from the cells that will have faces (with `fast` or without a
/// bevel and gap, only those with an empty neighbor): an estimate, so
/// that the room grows with the mesh and not with a solid's inside.
[[nodiscard]] std::size_t cellMeshRoom(const Voxel& v, double bevel, double offset, bool fast);

/// The mesh of a sphere shape (voxel_2_c::getMeshInternal): balls of
/// radius `sphereRad` joined by round connections, `recursion` levels of
/// subdivision; hollow with `innerRad` > 0, with holes of `holeDiam`
/// (negative: square). With `fast` the mesh is not closed.
[[nodiscard]] Polyhedron sphereMesh(const Voxel& v, float sphereRad, float connectionRad,
                                    float round, float offset, int recursion, float innerRad,
                                    float holeDiam, bool fast);

/// A box in mesh units, from its lowest corner to its highest.
struct MeshBox {
  std::array<float, 3> lo{};
  std::array<float, 3> hi{};
};

/// The box around the faces of shapeMesh(v, MeshStyle::Drawing) that a
/// view draws: not holes, not inside, with a normal (a face whose first
/// three corners lie in a line has none). On the grids the cell mesher
/// draws it comes from the corners of the faces cellMesh would make,
/// without making the mesh, and is the mesh's box float for float (but
/// for the sign of a zero). The sphere mesher (corners rounded to 1/256)
/// and the uniform mesher of the new grids (corners moved in by their
/// angles) place their corners by arithmetic of their own, so there it
/// is the mesh's box. None when nothing is drawn.
[[nodiscard]] std::optional<MeshBox> drawingBox(const Voxel& v);

}  // namespace sl::mesh
