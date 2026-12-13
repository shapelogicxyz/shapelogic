// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's mesh cache (engine/mesh_cache.h; SOLUTION-SELECT-SPEED-PLAN
// stage 4): the cache itself (every field of the key compared, the byte
// bound, least recently used out first), and through the engine: a mesh
// asked again is served from it, playback.mesh shares shape.mesh's, and
// every edit a mesh depends on gives a new one.
#include "convert.h"
#include "engine.h"
#include "mesh_cache.h"

#include "shapelogic/base/base64.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/grid/voxel.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::engine;

namespace {

// The reply of a call and the frames it sent.
struct Call {
  Json reply;
  std::vector<std::string> frames;
};

// An engine on a captured output (test_engine.cpp has the full one).
struct Harness {
  std::ostringstream out;
  std::ostringstream log;
  Engine engine{out, log};
  std::uint64_t next = 1;

  Call call(const std::string& method, const Json& params = Json::object()) {
    out.str("");
    const Json m = {{"jsonrpc", "2.0"}, {"id", next++}, {"method", method}, {"params", params}};
    engine.handleLine(m.dump());
    const std::string text = out.str();
    Call c;
    std::size_t at = 0;
    while (at < text.size()) {
      const std::size_t nl = text.find('\n', at);
      REQUIRE(nl != std::string::npos);
      const Json msg = Json::parse(text.substr(at, nl - at));
      at = nl + 1;
      if (msg.contains("method") && msg["method"] == "frame") {
        const auto n = msg["params"]["bytes"].get<std::size_t>();
        REQUIRE(at + n <= text.size());
        c.frames.push_back(text.substr(at, n));
        at += n;
      } else if (msg.contains("id")) {
        c.reply = msg;
      }
    }
    return c;
  }

  Json result(const std::string& method, const Json& params = Json::object()) {
    const Call c = call(method, params);
    INFO(method << ": " << c.reply.dump());
    REQUIRE(c.reply.contains("result"));
    return c.reply["result"];
  }

  // A mesh call: its frame's bytes (the reply's frame number aside, every
  // field of the reply is in them or beside them: the counts, box and
  // hotspot are compared too).
  struct Mesh {
    std::string frame;
    Json summary;
    bool operator==(const Mesh&) const = default;
  };
  Mesh mesh(const std::string& method, const Json& params) {
    const Call c = call(method, params);
    INFO(method << ": " << c.reply.dump());
    REQUIRE(c.reply.contains("result"));
    REQUIRE(c.frames.size() == 1);
    Json summary = c.reply["result"];
    summary["frame"].erase("frame");
    return Mesh{c.frames[0], summary};
  }
  Mesh shapeMesh(const Json& params) { return mesh("shape.mesh", params); }

  [[nodiscard]] MeshCache::Stats stats() { return engine.state().meshes.stats(); }

  // A mesh as the engine sent it before the cache (meshReply of the mesh
  // made there and then).
  Mesh direct(const mesh::DrawMesh& m) {
    out.str("");
    Json summary = meshReply(engine.state(), m);
    const std::string text = out.str();
    const std::size_t nl = text.find('\n');
    REQUIRE(nl != std::string::npos);
    summary["frame"].erase("frame");
    return Mesh{text.substr(nl + 1), summary};
  }
};

// A space of `grid`, its cells set by `fill` (x, y, z, value).
std::unique_ptr<Voxel> space(GridKind grid, unsigned int x, unsigned int y, unsigned int z,
                             const std::vector<std::array<unsigned int, 4>>& fill) {
  std::unique_ptr<Voxel> v = GridType(grid).makeVoxel(x, y, z);
  for (const auto& [cx, cy, cz, value] : fill) {
    v->set(cx, cy, cz, static_cast<VoxelType>(value));
  }
  return v;
}

mesh::DrawMesh someMesh(std::size_t floats) {
  mesh::DrawMesh m;
  m.positions.assign(floats, 1.0F);
  return m;
}

}  // namespace

TEST_CASE("mesh cache: every field of the key is compared", "[engine][mesh]") {
  const std::unique_ptr<Voxel> base = space(GridKind::Bricks, 2, 2, 1, {{0, 0, 0, 1}, {1, 0, 0, 1}});
  const MeshKey k = MeshKey::of(*base, mesh::MeshStyle::Drawing);
  CHECK(k == MeshKey::of(*base->clone(), mesh::MeshStyle::Drawing));

  // each one changed alone
  const auto differs = [&k](const Voxel& v, mesh::MeshStyle style = mesh::MeshStyle::Drawing) {
    CHECK_FALSE(k == MeshKey::of(v, style));
  };
  SECTION("cells") {
    differs(*space(GridKind::Bricks, 2, 2, 1, {{0, 0, 0, 1}, {1, 1, 0, 1}}));
  }
  SECTION("a cell's state") {
    differs(*space(GridKind::Bricks, 2, 2, 1, {{0, 0, 0, 1}, {1, 0, 0, Voxel::kVariable}}));
  }
  SECTION("a cell's color") {
    differs(*space(GridKind::Bricks, 2, 2, 1, {{0, 0, 0, 1}, {1, 0, 0, 1 | (3 << 2)}}));
  }
  SECTION("the size") {
    differs(*space(GridKind::Bricks, 2, 2, 2, {{0, 0, 0, 1}, {1, 0, 0, 1}}));
    // the same number of cells in another shape of box
    differs(*space(GridKind::Bricks, 4, 1, 1, {{0, 0, 0, 1}, {1, 0, 0, 1}}));
  }
  SECTION("the grid") {
    differs(*space(GridKind::Sliding, 2, 2, 1, {{0, 0, 0, 1}, {1, 0, 0, 1}}));
  }
  SECTION("the hotspot") {
    const std::unique_ptr<Voxel> v = base->clone();
    v->setHotspot(1, 0, 0);
    differs(*v);
  }
  SECTION("the pictures") {
    const std::unique_ptr<Voxel> v = base->clone();
    ShapeImage im;
    im.id = 0;
    im.box = {0, 0, 2, 1};
    v->setImage(im);
    differs(*v);
    const MeshKey with = MeshKey::of(*v, mesh::MeshStyle::Drawing);
    im.turn = 1;
    v->setImage(im);
    CHECK_FALSE(with == MeshKey::of(*v, mesh::MeshStyle::Drawing));
  }
  SECTION("the style") {
    differs(*base, mesh::MeshStyle::Flat);
    differs(*base, mesh::MeshStyle::Wireframe);
  }
  SECTION("a turn") {
    const std::unique_ptr<Voxel> v = base->clone();
    REQUIRE(v->transform(1));
    differs(*v);
  }
}

TEST_CASE("mesh cache: equal hashes are not equal keys", "[engine][mesh]") {
  const std::unique_ptr<Voxel> a = space(GridKind::Bricks, 2, 1, 1, {{0, 0, 0, 1}});
  const std::unique_ptr<Voxel> b = space(GridKind::Bricks, 2, 1, 1, {{1, 0, 0, 1}});
  MeshKey ka = MeshKey::of(*a, mesh::MeshStyle::Drawing);
  MeshKey kb = MeshKey::of(*b, mesh::MeshStyle::Drawing);
  // a collision, made by hand
  kb.hash = ka.hash;
  CHECK_FALSE(ka == kb);
  MeshCache cache;
  (void)cache.put(ka, someMesh(3));
  CHECK(cache.get(kb) == nullptr);
  (void)cache.put(kb, someMesh(6));
  CHECK(cache.get(ka)->positions.size() == 3);
  CHECK(cache.get(kb)->positions.size() == 6);
  CHECK(cache.stats().entries == 2);
}

TEST_CASE("mesh cache: bounded by bytes, the least recently used out first", "[engine][mesh]") {
  std::vector<MeshKey> keys;
  for (unsigned int i = 0; i < 4; i++) {
    keys.push_back(MeshKey::of(*space(GridKind::Bricks, 4, 1, 1, {{i, 0, 0, 1}}),
                               mesh::MeshStyle::Drawing));
  }
  // a mesh of 1000 floats and its key and bookkeeping: under 5000 bytes
  const std::size_t one = keys[0].bytes() + meshBytes(someMesh(1000));
  REQUIRE(one < 5000);
  MeshCache cache(3 * 5000);
  for (unsigned int i = 0; i < 3; i++) {
    (void)cache.put(keys[i], someMesh(1000));
  }
  CHECK(cache.stats().entries == 3);
  CHECK(cache.stats().bytes <= 3 * 5000);
  // key 0 used again, so key 1 is the one let go for key 3
  CHECK(cache.get(keys[0]) != nullptr);
  (void)cache.put(keys[3], someMesh(1000));
  CHECK(cache.stats().entries == 3);
  CHECK(cache.stats().bytes <= 3 * 5000);
  CHECK(cache.get(keys[1]) == nullptr);
  CHECK(cache.get(keys[0]) != nullptr);
  CHECK(cache.get(keys[2]) != nullptr);
  CHECK(cache.get(keys[3]) != nullptr);
  CHECK(cache.stats().hits == 4);
  CHECK(cache.stats().misses == 1);

  SECTION("a mesh handed out outlives its entry") {
    const std::shared_ptr<const mesh::DrawMesh> held = cache.get(keys[2]);
    cache.clear();
    CHECK(cache.stats().entries == 0);
    CHECK(cache.stats().bytes == 0);
    CHECK(held->positions.size() == 1000);
  }
  SECTION("a mesh bigger than the bound is handed back, not kept") {
    const std::shared_ptr<const mesh::DrawMesh> big = cache.put(keys[1], someMesh(10000));
    CHECK(big->positions.size() == 10000);
    CHECK(cache.get(keys[1]) == nullptr);
    CHECK(cache.stats().entries == 3);
  }
  SECTION("a key kept keeps its mesh") {
    const std::shared_ptr<const mesh::DrawMesh> again = cache.put(keys[3], someMesh(7));
    CHECK(again->positions.size() == 1000);
    CHECK(cache.stats().entries == 3);
  }
}

TEST_CASE("engine: a mesh asked again is served from the cache", "[engine][mesh]") {
  Harness h;
  h.result("document.new", {{"grid", "bricks"}});
  const std::string s = h.result("shape.create", {{"size", {3, 2, 1}}})["shape"];
  h.result("shape.setCells",
           {{"shape", s}, {"tool", "fixed"}, {"cells", {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {0, 1, 0}}}});
  CHECK(h.stats().entries == 0);

  const Harness::Mesh first = h.shapeMesh({{"shape", s}});
  CHECK(h.stats().misses == 1);
  CHECK(h.stats().hits == 0);
  CHECK(h.shapeMesh({{"shape", s}}) == first);
  CHECK(h.stats().hits == 1);

  // a turn and a style of their own
  const Harness::Mesh turned = h.shapeMesh({{"shape", s}, {"transformation", 5}});
  CHECK(h.stats().misses == 2);
  CHECK_FALSE(turned == first);
  CHECK(h.shapeMesh({{"shape", s}, {"transformation", 5}}) == turned);
  CHECK(h.stats().hits == 2);
  const Harness::Mesh flat = h.shapeMesh({{"shape", s}, {"style", "flat"}});
  CHECK(h.stats().misses == 3);
  CHECK(h.shapeMesh({{"shape", s}, {"style", "flat"}}) == flat);
  CHECK(h.stats().hits == 3);

  // another shape of the same content draws the same space
  const std::string copy = h.result("shape.duplicate", {{"shape", s}})["shape"];
  CHECK(h.shapeMesh({{"shape", copy}}) == first);
  CHECK(h.stats().hits == 4);

  // a transformation beyond the table is refused, as before, and kept out
  const Call bad = h.call("shape.mesh", {{"shape", s}, {"transformation", 48}});
  CHECK(bad.reply["error"]["data"]["errc"] == "invalid_argument");
  CHECK(h.stats().entries == 3);

  // a new document has other shapes: the cache is emptied
  h.result("document.new", {{"grid", "bricks"}});
  CHECK(h.stats().entries == 0);
  CHECK(h.stats().bytes == 0);
  h.result("document.open", {{"path", "tests/data/puzzles/perf/square-dissection-plates.xmpuzzle"}});
  (void)h.shapeMesh({{"shape", "s1"}});
  CHECK(h.stats().entries == 1);
  h.result("document.open", {{"path", "tests/data/puzzles/perf/square-dissection-plates.xmpuzzle"}});
  CHECK(h.stats().entries == 0);
}

TEST_CASE("engine: playback.mesh shares shape.mesh's meshes", "[engine][mesh][playback]") {
  Harness h;
  h.result("document.new", {{"grid", "bricks"}});
  const std::string box = h.result("shape.create", {{"size", {2, 2, 1}}})["shape"];
  h.result("shape.setBox", {{"shape", box}, {"tool", "fixed"}, {"from", {0, 0, 0}}, {"to", {1, 1, 0}}});
  const std::string el = h.result("shape.create", {{"size", {2, 2, 1}}})["shape"];
  h.result("shape.setCells", {{"shape", el}, {"tool", "fixed"}, {"cells", {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}}});
  const std::string dot = h.result("shape.create", {{"size", {1, 1, 1}}})["shape"];
  h.result("shape.setCells", {{"shape", dot}, {"tool", "fixed"}, {"cells", {{0, 0, 0}}}});
  const std::string p = h.result("problem.create")["problem"];
  h.result("problem.setResult", {{"problem", p}, {"shape", box}});
  h.result("problem.setPieceCount", {{"problem", p}, {"shape", el}, {"min", 1}, {"max", 1}});
  h.result("problem.setPieceCount", {{"problem", p}, {"shape", dot}, {"min", 1}, {"max", 1}});

  // a running solve changes the revision, not the shapes: the cache stays
  const Harness::Mesh before = h.shapeMesh({{"shape", el}});
  h.result("solve.start", {{"problem", p}});
  const app::Id id = *parseId(IdKind::Problem, p);
  REQUIRE(h.engine.state().document().solveWait(id).has_value());
  h.engine.poll();
  const std::uint64_t hits = h.stats().hits;
  CHECK(h.shapeMesh({{"shape", el}}) == before);
  CHECK(h.stats().hits == hits + 1);

  const Json page = h.result("solution.page", {{"problem", p}});
  REQUIRE_FALSE(page["rows"].empty());
  const std::string sol = page["rows"][0]["id"];
  const Json opened = h.result("playback.open", {{"problem", p}, {"solution", sol}});
  const std::string handle = opened["handle"];
  REQUIRE(opened["pieces"].size() == 2);
  std::vector<Harness::Mesh> assembled;
  for (unsigned int i = 0; i < opened["pieces"].size(); i++) {
    const Json& piece = opened["pieces"][i];
    // what the Solver asks: the shape in its placement's transformation
    assembled.push_back(h.shapeMesh({{"shape", piece["shape"]}, {"transformation", piece["orientation"]}}));
    const MeshCache::Stats was = h.stats();
    CHECK(h.mesh("playback.mesh", {{"handle", handle}, {"piece", i}}) == assembled.back());
    CHECK(h.stats().hits == was.hits + 1);
    CHECK(h.stats().misses == was.misses);
  }

  // the playback's shapes are copies made as it opened: an edit of the
  // shape changes shape.mesh's mesh, not the playback's
  const std::string edited = opened["pieces"][0]["shape"];
  h.result("shape.setCells", {{"shape", edited}, {"tool", "fixed"}, {"cells", {{1, 1, 0}}}});
  const Json& piece0 = opened["pieces"][0];
  CHECK_FALSE(h.shapeMesh({{"shape", edited}, {"transformation", piece0["orientation"]}}) == assembled[0]);
  CHECK(h.mesh("playback.mesh", {{"handle", handle}, {"piece", 0}}) == assembled[0]);
}

TEST_CASE("engine: each edit a mesh depends on gives a new mesh", "[engine][mesh]") {
  Harness h;
  h.result("document.new", {{"grid", "bricks"}});
  const std::string s = h.result("shape.create", {{"size", {3, 2, 1}}})["shape"];
  h.result("shape.setCells", {{"shape", s}, {"tool", "fixed"}, {"cells", {{0, 0, 0}, {1, 0, 0}}}});
  const Harness::Mesh first = h.shapeMesh({{"shape", s}});
  // a new mesh: a miss, and not the mesh before
  const auto fresh = [&h](const std::string& shape, const Harness::Mesh& was) {
    const std::uint64_t misses = h.stats().misses;
    const Harness::Mesh now = h.shapeMesh({{"shape", shape}});
    CHECK(h.stats().misses == misses + 1);
    CHECK_FALSE(now == was);
    return now;
  };

  SECTION("cells") {
    h.result("shape.setCells", {{"shape", s}, {"tool", "fixed"}, {"cells", {{0, 1, 0}}}});
    (void)fresh(s, first);
    // undone, the shape is what it was: its mesh is the first one, kept
    h.result("edit.undo");
    const std::uint64_t hits = h.stats().hits;
    CHECK(h.shapeMesh({{"shape", s}}) == first);
    CHECK(h.stats().hits == hits + 1);
    // a cell made variable
    h.result("shape.setCells", {{"shape", s}, {"tool", "variable"}, {"cells", {{1, 0, 0}}}});
    (void)fresh(s, first);
  }
  SECTION("color") {
    const std::string c = h.result("color.add", {{"rgb", "#c80a0a"}})["color"];
    h.result("shape.setCells", {{"shape", s}, {"tool", "paint"}, {"color", c}, {"cells", {{1, 0, 0}}}});
    const Harness::Mesh red = fresh(s, first);
    const std::string c2 = h.result("color.add", {{"rgb", "#0ac80a"}})["color"];
    h.result("shape.setCells", {{"shape", s}, {"tool", "paint"}, {"color", c2}, {"cells", {{1, 0, 0}}}});
    (void)fresh(s, red);
  }
  SECTION("size") {
    h.result("shape.resize", {{"shape", s}, {"size", {4, 2, 1}}});
    const std::uint64_t misses = h.stats().misses;
    (void)h.shapeMesh({{"shape", s}});
    CHECK(h.stats().misses == misses + 1);
  }
  SECTION("hotspot") {
    // the shape with its hotspot moved, from a file (no edit moves it
    // alone); a solve's start puts it back at the origin and leaves the
    // cells
    const std::string saved = h.result("document.saveBytes")["data"];
    const Result<std::string> xml = io::gunzipIfCompressed(base64Decode(saved).value());
    REQUIRE(xml.has_value());
    std::string text = *xml;
    const std::string tag = R"(<voxel x="3" y="2" z="1")";
    const std::size_t at = text.find(tag);
    REQUIRE(at != std::string::npos);
    text.insert(at + tag.size(), R"( hx="1")");
    h.result("document.openBytes", {{"data", base64Encode(text)}});
    const Harness::Mesh nudged = h.shapeMesh({{"shape", s}});
    CHECK(nudged.summary["hotspot"] == Json::array({1, 0, 0}));
    CHECK(nudged.frame == first.frame);
    const std::string box = h.result("shape.create", {{"size", {2, 1, 1}}})["shape"];
    h.result("shape.setBox", {{"shape", box}, {"tool", "fixed"}, {"from", {0, 0, 0}}, {"to", {1, 0, 0}}});
    const std::string p = h.result("problem.create")["problem"];
    h.result("problem.setResult", {{"problem", p}, {"shape", box}});
    h.result("problem.setPieceCount", {{"problem", p}, {"shape", s}, {"min", 1}, {"max", 1}});
    h.result("solve.prepare", {{"problem", p}});
    const app::Id id = *parseId(IdKind::Problem, p);
    REQUIRE(h.engine.state().document().solveWait(id).has_value());
    h.engine.poll();
    const Harness::Mesh moved = fresh(s, nudged);
    CHECK(moved.summary["hotspot"] == Json::array({0, 0, 0}));
    CHECK(moved.frame == nudged.frame);
  }
  SECTION("picture") {
    h.result("document.new", {{"grid", "sliding"}});
    const std::string t = h.result("shape.create", {{"size", {3, 2, 1}}})["shape"];
    h.result("shape.setCells", {{"shape", t}, {"tool", "fixed"}, {"cells", {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}}}});
    const Harness::Mesh plain = h.shapeMesh({{"shape", t}});
    CHECK(plain.summary["frame"]["arrays"]["imageUv"]["length"] == 0);
    // the first bytes of a 60 x 40 PNG: as much as the engine reads
    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + std::string("\0\0\0\x0dIHDR", 8) +
                            std::string("\0\0\0\x3c\0\0\0\x28\x08\x02\0\0\0", 13);
    h.result("shape.setImage", {{"shape", t}, {"data", base64Encode(png)}, {"fit", "crop"}, {"src", {0, 0, 60, 40}}});
    const Harness::Mesh pictured = fresh(t, plain);
    CHECK(pictured.summary["frame"]["arrays"]["imageUv"]["length"].get<int>() > 0);
    // the picture turned with the cells is another space; turned back, the
    // first picture's mesh again
    h.result("shape.task", {{"shape", t}, {"task", "rotate10"}});
    (void)fresh(t, pictured);
    h.result("edit.undo");
    const std::uint64_t hits = h.stats().hits;
    CHECK(h.shapeMesh({{"shape", t}}) == pictured);
    CHECK(h.stats().hits == hits + 1);
    // another part of the picture shown: the same box on the cells, so the
    // same mesh, but the key holds every field of the pictures
    const Json image = h.result("document.get")["shapes"][0]["images"][0]["image"];
    h.result("shape.setImage", {{"shape", t}, {"image", image}, {"fit", "stretch"}, {"src", {0, 0, 30, 40}}});
    const std::uint64_t misses = h.stats().misses;
    CHECK(h.shapeMesh({{"shape", t}}) == pictured);
    CHECK(h.stats().misses == misses + 1);
    h.result("shape.clearImage", {{"shape", t}});
    CHECK(h.shapeMesh({{"shape", t}}) == plain);
  }
  SECTION("grid") {
    h.result("document.convertGrid", {{"grid", "rhombic"}});
    CHECK(h.stats().entries == 0);
    const std::uint64_t misses = h.stats().misses;
    (void)h.shapeMesh({{"shape", s}});
    CHECK(h.stats().misses == misses + 1);
  }
}

// The replies are the bytes they were before the cache: each mesh, asked
// twice (made, then from the cache), is meshReply of the mesh
// Document::shapeMesh and PlaybackSampler::pieceMesh make, on one fixture
// of each grid (SWEEP in web/tests/helpers/fixtures.ts).
TEST_CASE("engine: a mesh from the cache is the mesh made without it", "[engine][mesh][playback]") {
  constexpr std::array<const char*, 9> kOnePerGrid = {
      "CubeInCage.xmpuzzle",           "Bermuda.xmpuzzle",
      "BallRoom_solved.xmpuzzle",      "AugmentedSecondStellation.xmpuzzle",
      "FourPieceTetrahedron.xmpuzzle", "test_sliding_solver.xmpuzzle",
      "test_stacking_hanoi.xmpuzzle",  "new-grids/HexSlab.xmpuzzle",
      "new-grids/CairoSlab.xmpuzzle",
  };
  Harness h;
  for (const char* name : kOnePerGrid) {
    INFO(name);
    h.result("document.open", {{"path", std::string("tests/data/puzzles/") + name}});
    const Json shapes = h.result("shape.list")["shapes"];
    REQUIRE_FALSE(shapes.empty());
    for (const Json& shape : shapes) {
      const std::string id = shape["id"];
      INFO(id);
      // (style, transformation; -1: none)
      const std::array<std::pair<mesh::MeshStyle, int>, 3> asks = {
          {{mesh::MeshStyle::Drawing, -1},
           {mesh::MeshStyle::Drawing, 3},
           {mesh::MeshStyle::Flat, 1}}};
      {
        for (const auto& [st, t] : asks) {
          const std::string style(nameOf(meshStyleNames(), st));
          INFO(style << ", transformation " << t);
          Json params = {{"shape", id}, {"style", style}};
          std::optional<unsigned int> turned;
          if (t >= 0) {
            params["transformation"] = t;
            turned = static_cast<unsigned int>(t);
          }
          const Result<mesh::DrawMesh> made =
              h.engine.state().document().shapeMesh(*parseId(IdKind::Shape, id), st, turned);
          if (!made) {
            // refused as before (a sphere shape that cannot take the turn)
            const Call c = h.call("shape.mesh", params);
            CHECK(c.reply["error"]["message"] == made.error().message);
            continue;
          }
          const Harness::Mesh expected = h.direct(*made);
          CHECK(h.shapeMesh(params) == expected);
          CHECK(h.shapeMesh(params) == expected);
        }
      }
    }
    // the playbacks of the first problem's first two solutions
    const Json problems = h.result("problem.list")["problems"];
    if (problems.empty()) {
      continue;
    }
    const Json rows = h.result("solution.page", {{"problem", problems[0]["id"]}, {"limit", 2}})["rows"];
    for (const Json& row : rows) {
      const Json opened = h.result("playback.open", {{"problem", problems[0]["id"]}, {"solution", row["id"]}});
      const std::string handle = opened["handle"];
      const app::PlaybackSampler& ps =
          h.engine.state().playbacks.at(*parseId(IdKind::Playback, handle));
      for (unsigned int i = 0; i < opened["pieces"].size(); i++) {
        const Harness::Mesh expected = h.direct(ps.pieceMesh(i));
        CHECK(h.mesh("playback.mesh", {{"handle", handle}, {"piece", i}}) == expected);
        CHECK(h.mesh("playback.mesh", {{"handle", handle}, {"piece", i}}) == expected);
      }
    }
  }
}

// Every tool-tab task the editor offers, on a shape whose meshes are kept:
// after it, and after its undo, each mesh is the one made without the
// cache (the key holds everything the mesh depends on). One fixture of each
// grid but stacking (whose shapes are discs: stacking.setDiscSize, below);
// the sliding shape carries a picture, which the turns and nudges move.
TEST_CASE("engine: every shape task gives the mesh made without the cache", "[engine][mesh][slow]") {
  constexpr std::array<const char*, 8> kOnePerGrid = {
      "CubeInCage.xmpuzzle",           "Bermuda.xmpuzzle",
      "BallRoom_solved.xmpuzzle",      "AugmentedSecondStellation.xmpuzzle",
      "FourPieceTetrahedron.xmpuzzle", "test_sliding_solver.xmpuzzle",
      "new-grids/HexSlab.xmpuzzle",    "new-grids/CairoSlab.xmpuzzle",
  };
  const std::vector<std::string> tasks = {
      "nudge0",       "nudge1",          "nudge2",          "nudge3",         "nudge4",
      "nudge5",       "rotate6",         "rotate7",         "rotate8",        "rotate9",
      "rotate10",     "rotate11",        "flip12",          "flip13",         "flip14",
      "prune",        "insideFixed",     "outsideFixed",    "insideVariable", "outsideVariable",
      "insideDecolor", "outsideDecolor", "double",          "triple",         "toOrigin",
      "center",       "minimize",        "nudge27",         "nudge28",        "nudge29",
      "nudge30",      "nudge31",         "nudge32",         "fillHoles",      "gridScale"};
  // the first 60 x 40 PNG bytes, as much as the engine reads (the picture case above)
  const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + std::string("\0\0\0\x0dIHDR", 8) +
                          std::string("\0\0\0\x3c\0\0\0\x28\x08\x02\0\0\0", 13);
  Harness h;
  for (const char* name : kOnePerGrid) {
    INFO(name);
    h.result("document.open", {{"path", std::string("tests/data/puzzles/") + name}});
    const Json shapes = h.result("shape.list")["shapes"];
    REQUIRE_FALSE(shapes.empty());
    const std::string id = shapes[0]["id"];
    if (std::string(name) == "test_sliding_solver.xmpuzzle") {
      h.result("shape.setImage", {{"shape", id}, {"data", base64Encode(png)}, {"fit", "crop"}, {"src", {0, 0, 60, 40}}});
    }
    // each mesh the views ask of the shape is the one made without the cache
    const auto same = [&h, &id](const char* when) {
      INFO(when);
      const std::array<std::pair<mesh::MeshStyle, int>, 3> asks = {
          {{mesh::MeshStyle::Drawing, -1}, {mesh::MeshStyle::Drawing, 1}, {mesh::MeshStyle::Flat, -1}}};
      for (const auto& [st, t] : asks) {
        Json params = {{"shape", id}, {"style", std::string(nameOf(meshStyleNames(), st))}};
        std::optional<unsigned int> turned;
        if (t >= 0) {
          params["transformation"] = t;
          turned = static_cast<unsigned int>(t);
        }
        const Result<mesh::DrawMesh> made =
            h.engine.state().document().shapeMesh(*parseId(IdKind::Shape, id), st, turned);
        if (!made) {
          continue;  // a turn the shape cannot take (spheres)
        }
        CHECK(h.shapeMesh(params) == h.direct(*made));
      }
    };
    same("before");
    int done = 0;
    for (const std::string& task : tasks) {
      INFO(task);
      const Call c = h.call("shape.task", {{"shape", id}, {"task", task}});
      if (!c.reply.contains("result") || !c.reply["result"]["changed"].get<bool>()) {
        continue;  // not on this grid, or nothing to do
      }
      done++;
      same("after the task");
      h.result("edit.undo");
      same("after its undo");
    }
    CHECK(done > 0);
  }
}

// A stacking disc's size and a color taken away change the cells: the
// meshes after them are the ones made without the cache.
TEST_CASE("engine: a disc's size and a color removed give the mesh made without the cache",
          "[engine][mesh]") {
  Harness h;
  const auto same = [&h](const std::string& id) {
    const Result<mesh::DrawMesh> made =
        h.engine.state().document().shapeMesh(*parseId(IdKind::Shape, id), mesh::MeshStyle::Drawing, 0);
    REQUIRE(made.has_value());
    CHECK(h.shapeMesh({{"shape", id}, {"transformation", 0}}) == h.direct(*made));
  };
  SECTION("disc size") {
    h.result("document.open", {{"path", "tests/data/puzzles/test_stacking_hanoi.xmpuzzle"}});
    const std::string id = h.result("shape.list")["shapes"][0]["id"];
    same(id);
    const Harness::Mesh before = h.shapeMesh({{"shape", id}, {"transformation", 0}});
    h.result("stacking.setDiscSize", {{"shape", id}, {"size", 5}});
    same(id);
    CHECK_FALSE(h.shapeMesh({{"shape", id}, {"transformation", 0}}) == before);
  }
  SECTION("color removed") {
    h.result("document.new", {{"grid", "bricks"}});
    const std::string s = h.result("shape.create", {{"size", {3, 1, 1}}})["shape"];
    h.result("shape.setCells", {{"shape", s}, {"tool", "fixed"}, {"cells", {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}}}});
    const std::string c1 = h.result("color.add", {{"rgb", "#c80a0a"}})["color"];
    const std::string c2 = h.result("color.add", {{"rgb", "#0ac80a"}})["color"];
    h.result("shape.setCells", {{"shape", s}, {"tool", "paint"}, {"color", c1}, {"cells", {{0, 0, 0}}}});
    h.result("shape.setCells", {{"shape", s}, {"tool", "paint"}, {"color", c2}, {"cells", {{2, 0, 0}}}});
    same(s);
    // the second color becomes the first: the cells' colors are renumbered
    h.result("color.delete", {{"color", c1}});
    same(s);
  }
}

// The Solver's playback draws the assembled view's meshes (player.ts):
// playback.mesh of a piece is the frame shape.mesh sends for its shape in
// its orientation, in every style a view draws (a stacking disc's hotspot,
// which the frame does not hold, is the only difference).
TEST_CASE("engine: playback.mesh sends shape.mesh's frame for the piece's orientation",
          "[engine][mesh][playback]") {
  constexpr std::array<const char*, 9> kOnePerGrid = {
      "CubeInCage.xmpuzzle",           "Bermuda.xmpuzzle",
      "BallRoom_solved.xmpuzzle",      "AugmentedSecondStellation.xmpuzzle",
      "FourPieceTetrahedron.xmpuzzle", "test_sliding_solver.xmpuzzle",
      "test_stacking_hanoi.xmpuzzle",  "new-grids/HexSlab.xmpuzzle",
      "new-grids/CairoSlab.xmpuzzle",
  };
  Harness h;
  int compared = 0;
  for (const char* name : kOnePerGrid) {
    INFO(name);
    h.result("document.open", {{"path", std::string("tests/data/puzzles/") + name}});
    const Json problems = h.result("problem.list")["problems"];
    if (problems.empty()) {
      continue;
    }
    const Json rows = h.result("solution.page", {{"problem", problems[0]["id"]}, {"limit", 2}})["rows"];
    for (const Json& row : rows) {
      const Json opened = h.result("playback.open", {{"problem", problems[0]["id"]}, {"solution", row["id"]}});
      const std::string handle = opened["handle"];
      for (unsigned int i = 0; i < opened["pieces"].size(); i++) {
        const Json& piece = opened["pieces"][i];
        for (const char* style : {"drawing", "flat", "wireframe"}) {
          INFO("piece " << i << ", " << style);
          const Harness::Mesh played =
              h.mesh("playback.mesh", {{"handle", handle}, {"piece", i}, {"style", style}});
          const Harness::Mesh shown = h.shapeMesh(
              {{"shape", piece["shape"]}, {"style", style}, {"transformation", piece["orientation"]}});
          CHECK(played.frame == shown.frame);
          Json a = played.summary;
          Json b = shown.summary;
          a.erase("hotspot");
          b.erase("hotspot");
          CHECK(a == b);
          compared++;
        }
      }
    }
  }
  CHECK(compared > 0);
}
