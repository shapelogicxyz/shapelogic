// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's drawing meshes kept by content (mesh_cache.h).
#include "mesh_cache.h"

#include "shapelogic/grid/voxel.h"

#include <functional>
#include <iterator>
#include <span>
#include <string_view>
#include <utility>

namespace sl::engine {

namespace {

// boost::hash_combine's step, on 64 bits
void mix(std::uint64_t& h, std::uint64_t v) {
  h ^= v + 0x9e3779b97f4a7c15ULL + (h << 12) + (h >> 4);
}

template <class T>
std::size_t capacityBytes(const std::vector<T>& v) {
  return v.capacity() * sizeof(T);
}

}  // namespace

MeshKey MeshKey::of(const Voxel& space, mesh::MeshStyle style) {
  MeshKey k;
  k.grid = space.getGridType();
  k.size = {space.getX(), space.getY(), space.getZ()};
  const std::span<const VoxelType> cells = space.cells();
  k.cells.assign(cells.begin(), cells.end());
  k.hotspot = {space.getHx(), space.getHy(), space.getHz()};
  k.images = space.getImages();
  k.style = style;

  std::uint64_t h = std::hash<std::string_view>{}(
      std::string_view(reinterpret_cast<const char*>(k.cells.data()), k.cells.size()));
  mix(h, static_cast<std::uint64_t>(k.grid.getType()));
  for (const unsigned int s : k.size) {
    mix(h, s);
  }
  for (const int c : k.hotspot) {
    mix(h, static_cast<std::uint32_t>(c));
  }
  for (const ShapeImage& im : k.images) {
    mix(h, im.turn);
    for (const int b : im.box) {
      mix(h, static_cast<std::uint32_t>(b));
    }
  }
  mix(h, static_cast<std::uint64_t>(style));
  k.hash = h;
  return k;
}

bool MeshKey::operator==(const MeshKey& other) const {
  return hash == other.hash && grid == other.grid && size == other.size &&
         hotspot == other.hotspot && style == other.style && cells == other.cells &&
         images == other.images;
}

std::size_t MeshKey::bytes() const {
  return sizeof(MeshKey) + capacityBytes(cells) + capacityBytes(images);
}

std::size_t meshBytes(const mesh::DrawMesh& m) {
  return sizeof(mesh::DrawMesh) + capacityBytes(m.positions) + capacityBytes(m.normals) +
         capacityBytes(m.indices) + capacityBytes(m.voxel) + capacityBytes(m.voxelFace) +
         capacityBytes(m.flags) + capacityBytes(m.color) + capacityBytes(m.polygon) +
         capacityBytes(m.edgeLines) + capacityBytes(m.imageUv);
}

MeshCache::Order::iterator MeshCache::find(const MeshKey& key) {
  const auto [from, to] = byHash_.equal_range(key.hash);
  for (auto it = from; it != to; ++it) {
    if (it->second->key == key) {
      return it->second;
    }
  }
  return order_.end();
}

std::shared_ptr<const mesh::DrawMesh> MeshCache::get(const MeshKey& key) {
  const Order::iterator it = find(key);
  if (it == order_.end()) {
    misses_++;
    return nullptr;
  }
  hits_++;
  order_.splice(order_.begin(), order_, it);
  return it->mesh;
}

std::shared_ptr<const mesh::DrawMesh> MeshCache::put(MeshKey key, mesh::DrawMesh mesh) {
  if (const Order::iterator it = find(key); it != order_.end()) {
    order_.splice(order_.begin(), order_, it);
    return it->mesh;
  }
  // (an entry's list node and its index node beside the key and the mesh)
  const std::size_t bytes = key.bytes() + meshBytes(mesh) + sizeof(Entry) + 4 * sizeof(void*);
  auto kept = std::make_shared<const mesh::DrawMesh>(std::move(mesh));
  if (bytes > maxBytes_) {
    return kept;
  }
  const std::uint64_t hash = key.hash;
  order_.push_front(Entry{std::move(key), kept, bytes});
  byHash_.emplace(hash, order_.begin());
  bytes_ += bytes;
  while (bytes_ > maxBytes_) {
    const Order::iterator last = std::prev(order_.end());
    const auto [from, to] = byHash_.equal_range(last->key.hash);
    for (auto it = from; it != to; ++it) {
      if (it->second == last) {
        byHash_.erase(it);
        break;
      }
    }
    bytes_ -= last->bytes;
    order_.erase(last);
  }
  return kept;
}

void MeshCache::clear() {
  byHash_.clear();
  order_.clear();
  bytes_ = 0;
}

MeshCache::Stats MeshCache::stats() const {
  return Stats{hits_, misses_, order_.size(), bytes_};
}

}  // namespace sl::engine
