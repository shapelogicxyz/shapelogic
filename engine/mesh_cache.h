// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The engine's drawing meshes kept by content, so that a piece's mesh is
/// made once: shape.mesh and playback.mesh ask for the same meshes (a
/// solution's pieces in their assembly orientations), and a choice of
/// another solution asks for most of them again.

#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/shape_image.h"
#include "shapelogic/grid/types.h"
#include "shapelogic/mesh/draw_mesh.h"
#include "shapelogic/mesh/voxel_mesh.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
class Voxel;
}

namespace sl::engine {

/// Everything mesh::shapeDrawMesh(space, style) reads of the space it
/// draws: its grid, size and cells (states and colors), its hotspot and
/// its pictures (imageUv), with the style. The space is the one drawn, so
/// a turned piece's key is its turned copy's (app::orientedShape): the
/// transformation is in the cells, the size, the hotspot and the
/// pictures' turn, and two asks that draw the same space share a mesh. A
/// content key, not a revision: a running solve changes the revision
/// without changing a shape, and a playback's shapes are copies that
/// outlive edits. Two keys are equal only when every field is (the hash
/// only finds the candidates).
struct MeshKey {
  GridType grid;
  std::array<unsigned int, 3> size{};
  std::vector<VoxelType> cells;
  std::array<int, 3> hotspot{};
  /// All of them, though imageUv reads only the bottom one's box and turn:
  /// a key too fine costs a mesh made again, one too coarse a wrong mesh.
  ShapeImages images;
  mesh::MeshStyle style = mesh::MeshStyle::Drawing;
  /// Of every field above.
  std::uint64_t hash = 0;

  /// The key of `space` drawn in `style`.
  [[nodiscard]] static MeshKey of(const Voxel& space, mesh::MeshStyle style);

  bool operator==(const MeshKey& other) const;
  /// The memory the key holds.
  [[nodiscard]] std::size_t bytes() const;
};

/// The memory a mesh holds: its arrays' capacities (toDrawMesh reserves
/// them from the half-edges, which can be more than the vertices kept).
[[nodiscard]] std::size_t meshBytes(const mesh::DrawMesh& m);

/// Drawing meshes by MeshKey, bounded by bytes, the least recently used
/// let go first. Only the main loop calls it now. Each call (get, put,
/// clear, stats) is whole in itself and a mesh is handed out as a
/// shared_ptr that outlives its entry, so a mutex taken inside each call is
/// all that meshes built on other threads need (docs/ARCHITECTURE.md's
/// engine rules).
class MeshCache {
 public:
  /// The bound: 128 MiB, measured on the biggest puzzle at hand,
  /// tests/data/puzzles/perf/square-dissection-plates.xmpuzzle (9 plates
  /// of 340 to 600 cells, a 65 x 65 tray): a choice of one of its
  /// solutions keeps 12.5 MB, all 11 solutions 15 meshes and 21.8 MB, and
  /// every one of its 10 shapes in all three styles a view draws (drawing
  /// 25.1 MB, flat 2.8, wire frame 11.1) 39 MB. So this holds such a
  /// puzzle's every mesh three times over, while the engine stays small
  /// beside the solves' memory (searchMemoryGB) and the renderer's own
  /// copies of the meshes. The bytes are the arrays' capacities, which
  /// for the drawing style are the frame's bytes within 0.1%. A mesh
  /// bigger than the bound is sent without being kept.
  static constexpr std::size_t kDefaultMaxBytes = std::size_t{128} << 20;

  /// A cache holding at most `maxBytes` (keys and meshes).
  explicit MeshCache(std::size_t maxBytes = kDefaultMaxBytes) : maxBytes_(maxBytes) {}

  /// The mesh of `key`, made the most recently used; null when there is
  /// none (counted as a miss).
  [[nodiscard]] std::shared_ptr<const mesh::DrawMesh> get(const MeshKey& key);

  /// Keeps `mesh` under `key` (the least recently used let go until the
  /// bound holds) and hands it back. A key already kept keeps its mesh,
  /// which is handed back (the same content makes the same mesh); a mesh
  /// bigger than the bound is handed back without being kept.
  std::shared_ptr<const mesh::DrawMesh> put(MeshKey key, mesh::DrawMesh mesh);

  /// Lets every mesh go: a new document (open, new) has other shapes.
  void clear();

  /// What the cache holds and has served, for the tests and the log.
  struct Stats {
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::size_t entries = 0;
    std::size_t bytes = 0;
  };
  [[nodiscard]] Stats stats() const;

 private:
  struct Entry {
    MeshKey key;
    std::shared_ptr<const mesh::DrawMesh> mesh;
    std::size_t bytes = 0;
  };
  using Order = std::list<Entry>;

  /// The entry of `key`, or end().
  Order::iterator find(const MeshKey& key);

  std::size_t maxBytes_;
  std::size_t bytes_ = 0;
  std::uint64_t hits_ = 0;
  std::uint64_t misses_ = 0;
  /// The most recently used first.
  Order order_;
  /// The entries by their key's hash.
  std::unordered_multimap<std::uint64_t, Order::iterator> byHash_;
};

}  // namespace sl::engine
