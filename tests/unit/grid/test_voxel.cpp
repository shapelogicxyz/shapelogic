// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from test/test_voxel.cpp of the original.

#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/grid/voxel.h"
#include "grid_test_helpers.h"

#include <catch2/catch_test_macros.hpp>



#include <memory>
#include <vector>

using namespace sl;
using namespace sl::test;

TEST_CASE("voxel: a new space has the requested size and is empty", "[voxel]") {
  /* ported from the old Boost voxel_0_test */
  GridType gt(GridKind::Bricks);
  std::unique_ptr<Voxel> v = makeVoxel(gt, 1, 2, 3);

  REQUIRE(v->getX() == 1);
  REQUIRE(v->getY() == 2);
  REQUIRE(v->getZ() == 3);
  REQUIRE(v->getXYZ() == 6);

  for (unsigned int i = 0; i < v->getXYZ(); i++) {
    REQUIRE(v->getState(i) == Voxel::kEmpty);
  }
}

TEST_CASE("voxel: every grid builds an empty space of the right size", "[voxel]") {
  for (GridKind t : kAllGrids) {
    INFO("grid " << toString(t));
    GridType gt(t);
    std::unique_ptr<Voxel> v = makeVoxel(gt, 2, 3, 4);

    REQUIRE(v->getX() == 2);
    REQUIRE(v->getY() == 3);
    REQUIRE(v->getZ() == 4);
    REQUIRE(v->getXYZ() == 24);
    REQUIRE(v->countState(Voxel::kEmpty) == 24);
    REQUIRE(v->countState(Voxel::kFilled) == 0);
    REQUIRE(v->getGridType().getType() == t);
  }
}

TEST_CASE("voxel: setState and getState agree on all three states", "[voxel]") {
  for (GridKind t : kAllGrids) {
    INFO("grid " << toString(t));
    GridType gt(t);
    std::unique_ptr<Voxel> v = makeVoxel(gt, 3, 1, 1);

    v->setState(0, 0, 0, Voxel::kFilled);
    v->setState(1, 0, 0, Voxel::kVariable);
    /* (2,0,0) stays empty */

    REQUIRE(v->isFilled(0, 0, 0));
    REQUIRE(v->isVariable(1, 0, 0));
    REQUIRE(v->isEmpty(2, 0, 0));

    REQUIRE(v->countState(Voxel::kFilled) == 1);
    REQUIRE(v->countState(Voxel::kVariable) == 1);
    REQUIRE(v->countState(Voxel::kEmpty) == 1);
  }
}

TEST_CASE("voxel: color is independent of state", "[voxel]") {
  GridType gt(GridKind::Bricks);
  std::unique_ptr<Voxel> v = makeVoxel(gt, 2, 1, 1);

  v->setState(0, 0, 0, Voxel::kFilled);
  v->setColor(0, 0, 0, 5);

  REQUIRE(v->isFilled(0, 0, 0));
  REQUIRE(v->getColor(0, 0, 0) == 5);

  /* changing state must not disturb the color */
  v->setState(0, 0, 0, Voxel::kVariable);
  REQUIRE(v->isVariable(0, 0, 0));
  REQUIRE(v->getColor(0, 0, 0) == 5);

  /* and changing color must not disturb the state */
  v->setColor(0, 0, 0, 63);
  REQUIRE(v->isVariable(0, 0, 0));
  REQUIRE(v->getColor(0, 0, 0) == 63);
}

TEST_CASE("voxel: get2 returns empty outside the space", "[voxel]") {
  GridType gt(GridKind::Bricks);
  std::unique_ptr<Voxel> v = makeVoxel(gt, 2, 2, 2);
  v->setAll(Voxel::kFilled);

  /* inside is filled */
  REQUIRE(v->getState2(0, 0, 0) == Voxel::kFilled);
  REQUIRE(v->getState2(1, 1, 1) == Voxel::kFilled);

  /* every direction out of bounds reads as empty, never as a crash */
  REQUIRE(v->getState2(-1, 0, 0) == Voxel::kEmpty);
  REQUIRE(v->getState2(0, -1, 0) == Voxel::kEmpty);
  REQUIRE(v->getState2(0, 0, -1) == Voxel::kEmpty);
  REQUIRE(v->getState2(2, 0, 0) == Voxel::kEmpty);
  REQUIRE(v->getState2(0, 2, 0) == Voxel::kEmpty);
  REQUIRE(v->getState2(0, 0, 2) == Voxel::kEmpty);

  REQUIRE(v->isEmpty2(-1, -1, -1));
  REQUIRE(v->isFilled2(1, 1, 1));
}

TEST_CASE("voxel: the ASCII fixture helper maps axis extents without transposition", "[voxel]") {
  /*
   * The dimensions here are all different (3, 2, 1), so a fromLayers that
   * assigned the extents to the wrong axes -- e.g. building a 2x3x1 space
   * instead of 3x2x1 -- is caught here. This case proves the EXTENT
   * mapping; it cannot by itself prove the coordinate mapping, because its
   * one filled voxel has two zero coordinates (see the companion case
   * below for that).
   */
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "..#",
      "..." },
  });

  REQUIRE(v->getX() == 3);
  REQUIRE(v->getY() == 2);
  REQUIRE(v->getZ() == 1);
}

TEST_CASE("voxel: the ASCII fixture helper maps axis positions without transposition", "[voxel]") {
  /*
   * A cubic 3x3x3 space, so no pairwise axis swap changes the extents (an
   * extent-only check like the case above would be blind here). The one
   * filled voxel sits at (x=2, y=1, z=0) -- three mutually distinct
   * coordinates -- so every one of the three possible pairwise swaps
   * (X<->Y, X<->Z, Y<->Z) relocates it to a different, still in-bounds,
   * position:
   *   X<->Y swap -> (1,2,0)   X<->Z swap -> (0,1,2)   Y<->Z swap -> (2,0,1)
   * None of those coincide with (2,1,0), so a positional REQUIRE catches
   * every swap directly, without depending on a bt_assert bounds-check
   * exception (which compiles away under -DNDEBUG).
   */
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "...",
      "..#",
      "..." },
    { "...",
      "...",
      "..." },
    { "...",
      "...",
      "..." },
  });

  REQUIRE(v->isFilled(2, 1, 0));
  REQUIRE(v->countState(Voxel::kFilled) == 1);
}

TEST_CASE("voxel: the ASCII fixture helper places voxels where it says", "[voxel]") {
  GridType gt(GridKind::Bricks);

  /* an L in the z=0 layer, one lone voxel in z=1 */
  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "##",
      "#." },
    { "#.",
      ".." },
  });

  REQUIRE(v->getX() == 2);
  REQUIRE(v->getY() == 2);
  REQUIRE(v->getZ() == 2);

  REQUIRE(v->isFilled(0, 0, 0));
  REQUIRE(v->isFilled(1, 0, 0));
  REQUIRE(v->isFilled(0, 1, 0));
  REQUIRE(v->isEmpty(1, 1, 0));

  REQUIRE(v->isFilled(0, 0, 1));
  REQUIRE(v->isEmpty(1, 0, 1));

  REQUIRE(v->countState(Voxel::kFilled) == 4);
}

TEST_CASE("voxel: fromLayers pads ragged rows and maps '+' to VX_VARIABLE", "[voxel]") {
  GridType gt(GridKind::Bricks);

  /*
   * layer 0 has a single 4-char row; layer 1 has three 1-char rows. The
   * space must be padded out to the widest row (sx=4) and the tallest
   * layer (sy=3), and every character not supplied by the ragged art
   * must default to VX_EMPTY rather than being left uninitialized.
   */
  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "+..#" },
    { "#", "+", "." },
  });

  REQUIRE(v->getX() == 4);
  REQUIRE(v->getY() == 3);
  REQUIRE(v->getZ() == 2);

  /* '+' maps to VX_VARIABLE */
  REQUIRE(v->isVariable(0, 0, 0));
  REQUIRE(v->isVariable(0, 1, 1));

  /* '#' still maps to VX_FILLED in the same ragged art */
  REQUIRE(v->isFilled(3, 0, 0));
  REQUIRE(v->isFilled(0, 0, 1));

  /* a cell past the end of a row shorter than the widest row is padded empty */
  REQUIRE(v->isEmpty(1, 0, 1));

  /* a row past the end of a layer with fewer rows than the tallest layer is padded empty */
  REQUIRE(v->isEmpty(0, 2, 0));

  REQUIRE(v->countState(Voxel::kVariable) == 2);
  REQUIRE(v->countState(Voxel::kFilled) == 2);
}

TEST_CASE("voxel: getIndex and indexToXYZ are inverses over the whole space", "[voxel][index]") {
  for (GridKind t : kAllGrids) {
    INFO("grid " << toString(t));
    GridType gt(t);
    std::unique_ptr<Voxel> v = makeVoxel(gt, 3, 4, 5);

    for (unsigned int z = 0; z < v->getZ(); z++) {
      for (unsigned int y = 0; y < v->getY(); y++) {
        for (unsigned int x = 0; x < v->getX(); x++) {
          const unsigned int idx = v->getIndex(x, y, z);
          REQUIRE(idx < v->getXYZ());

          unsigned int rx = 0, ry = 0, rz = 0;
          REQUIRE(v->indexToXYZ(idx, &rx, &ry, &rz));
          REQUIRE(rx == x);
          REQUIRE(ry == y);
          REQUIRE(rz == z);
        }
      }
    }
  }
}

TEST_CASE("voxel: every index maps to a distinct coordinate", "[voxel][index]") {
  GridType gt(GridKind::Bricks);
  std::unique_ptr<Voxel> v = makeVoxel(gt, 3, 4, 5);

  std::vector<bool> seen(v->getXYZ(), false);

  for (unsigned int i = 0; i < v->getXYZ(); i++) {
    unsigned int x = 0, y = 0, z = 0;
    REQUIRE(v->indexToXYZ(i, &x, &y, &z));

    const unsigned int back = v->getIndex(x, y, z);
    REQUIRE(back == i);

    REQUIRE_FALSE(seen[i]);
    seen[i] = true;
  }

  for (bool s : seen) {
    REQUIRE(s);
  }
}

TEST_CASE("voxel: the bounding box tracks the filled voxels", "[voxel][bbox]") {
  GridType gt(GridKind::Bricks);

  /* a single voxel at (1,1,0) in a 3x3x1 space */
  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "...",
      ".#.",
      "..." },
  });

  REQUIRE(v->boundX1() == 1);
  REQUIRE(v->boundX2() == 1);
  REQUIRE(v->boundY1() == 1);
  REQUIRE(v->boundY2() == 1);
  REQUIRE(v->boundZ1() == 0);
  REQUIRE(v->boundZ2() == 0);
}

TEST_CASE("voxel: minimizePiece crops to the bounding box", "[voxel][bbox]") {
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "....",
      ".##.",
      "....",
      "...." },
  });

  const unsigned int before = v->countState(Voxel::kFilled);
  REQUIRE(before == 2);

  v->minimizePiece();

  /* the shape survives, the padding does not */
  REQUIRE(v->countState(Voxel::kFilled) == before);
  REQUIRE(v->getX() == 2);
  REQUIRE(v->getY() == 1);
  REQUIRE(v->getZ() == 1);
  REQUIRE(v->isFilled(0, 0, 0));
  REQUIRE(v->isFilled(1, 0, 0));
}

TEST_CASE("voxel: translate moves the shape and fills the vacated cells", "[voxel][bbox]") {
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "#..",
      "...",
      "..." },
  });

  REQUIRE(v->isFilled(0, 0, 0));

  v->translate(1, 1, 0, Voxel::kEmpty);

  REQUIRE(v->isEmpty(0, 0, 0));
  REQUIRE(v->isFilled(1, 1, 0));
  REQUIRE(v->countState(Voxel::kFilled) == 1);
}

TEST_CASE("voxel: translating out and back is the identity", "[voxel][bbox]") {
  GridType gt(GridKind::Bricks);

  /* the shape must sit clear of the boundary in the direction of travel on
     EVERY axis: anything shifted off the edge cannot come back, so a round
     trip is lossless only when nothing falls off. Two filled cells, one
     per z-layer, so the round trip genuinely exercises dz (a sign error in
     translate's z branch would otherwise pass the whole suite unnoticed:
     no other case here ever passes a non-zero dz). */
  std::unique_ptr<Voxel> original = fromLayers(gt, {
    { "....",
      ".#..",
      "...." },
    { "....",
      ".#..",
      "...." },
    { "....",
      "....",
      "...." },
  });
  std::unique_ptr<Voxel> moved = original->clone();

  moved->translate(1, -1, 1, Voxel::kEmpty);
  moved->translate(-1, 1, -1, Voxel::kEmpty);

  REQUIRE(*moved == *original);
}

TEST_CASE("voxel: resize keeps the overlapping region", "[voxel][bbox]") {
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "##",
      "##" },
  });

  REQUIRE(v->countState(Voxel::kFilled) == 4);

  /* growing keeps every voxel and pads with the filler */
  v->resize(4, 4, 1, Voxel::kEmpty);
  REQUIRE(v->getX() == 4);
  REQUIRE(v->getY() == 4);
  REQUIRE(v->countState(Voxel::kFilled) == 4);
  REQUIRE(v->isFilled(0, 0, 0));
  REQUIRE(v->isFilled(1, 1, 0));
  REQUIRE(v->isEmpty(3, 3, 0));

  /* shrinking discards what falls outside */
  v->resize(1, 1, 1, Voxel::kEmpty);
  REQUIRE(v->getX() == 1);
  REQUIRE(v->countState(Voxel::kFilled) == 1);
}

TEST_CASE("voxel: the hotspot defaults to the origin and moves when set", "[voxel][hotspot]") {
  GridType gt(GridKind::Bricks);
  std::unique_ptr<Voxel> v = makeVoxel(gt, 3, 3, 3);

  REQUIRE(v->getHx() == 0);
  REQUIRE(v->getHy() == 0);
  REQUIRE(v->getHz() == 0);

  v->setHotspot(1, 2, 0);

  REQUIRE(v->getHx() == 1);
  REQUIRE(v->getHy() == 2);
  REQUIRE(v->getHz() == 0);
}

TEST_CASE("voxel: scaling up multiplies the filled voxel count", "[voxel][scale]") {
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "#." },
  });

  const unsigned int before = v->countState(Voxel::kFilled);
  REQUIRE(before == 1);

  v->scale(2, false);

  /* each voxel becomes a 2x2x2 block */
  REQUIRE(v->countState(Voxel::kFilled) == before * 8);
}

TEST_CASE("voxel: scaling up then down is the identity", "[voxel][scale]") {
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> original = fromLayers(gt, {
    { "##",
      "#." },
  });
  std::unique_ptr<Voxel> roundtrip = original->clone();

  roundtrip->scale(2, false);
  REQUIRE(roundtrip->scaleDown(2, true));

  REQUIRE(roundtrip->countState(Voxel::kFilled)
          == original->countState(Voxel::kFilled));
  REQUIRE(roundtrip->identicalInBB(*original));
}

TEST_CASE("voxel: scaleDown refuses a shape smaller than the divisor", "[voxel][scale]") {
  GridType gt(GridKind::Bricks);

  /* a single voxel cannot be halved. This only exercises the size guard at
     voxel_0.cpp:256 (sx < by || sy < by || sz < by); it never reaches the
     block-uniformity scan at voxel_0.cpp:258-272, which needs a shape at
     least as large as the divisor in every dimension. */
  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "#" },
  });

  REQUIRE_FALSE(v->scaleDown(2, false));
}

TEST_CASE("voxel: scaleDown refuses a block that is not uniform", "[voxel][scale]") {
  GridType gt(GridKind::Bricks);

  /* a 2x2x2 space, exactly the size of the divisor, so the size guard at
     voxel_0.cpp:256 passes and the block-uniformity scan at :258-272 is
     actually reached. Its single candidate 2x2x2 block is one filled cell
     among seven empty ones, so no shift (shx/shy/shz) can make it uniform:
     the scan must return false for every shift, and the function as a
     whole returns false. */
  std::unique_ptr<Voxel> v = fromLayers(gt, {
    { "#.",
      ".." },
    { "..",
      ".." },
  });

  REQUIRE_FALSE(v->scaleDown(2, false));
}

TEST_CASE("voxel: getMirrorTransform finds the mirror of a chiral shape", "[voxel][mirror]") {
  GridType gt(GridKind::Bricks);

  /* an S/Z tetromino pair: chiral in the plane, so one is the other's mirror */
  std::unique_ptr<Voxel> s = fromLayers(gt, {
    { ".##",
      "##." },
  });
  std::unique_ptr<Voxel> z = fromLayers(gt, {
    { "##.",
      ".##" },
  });

  const unsigned char tr = s->getMirrorTransform(*z);

  /* 0 means "no mirror transformation relates these two" */
  INFO("mirror transform " << static_cast<int>(tr));
  REQUIRE(tr != 0);

  /* getMirrorTransform searches only the mirror range and returns 0 when no
     mirror transformation relates the two shapes. An achiral shape IS related
     to itself by one, so a square also answers non-zero. (voxel.cpp:265) */
  std::unique_ptr<Voxel> square = fromLayers(gt, {
    { "##",
      "##" },
  });
  REQUIRE(square->getMirrorTransform(*square) != 0);
}

TEST_CASE("voxel: identicalInBB is color-sensitive", "[voxel]") {
  GridType gt(GridKind::Bricks);

  /* two copies with identical geometry, differing only in the color of
     one filled cell */
  std::unique_ptr<Voxel> a = fromLayers(gt, {
    { "##" },
  });
  std::unique_ptr<Voxel> b = a->clone();
  b->setColor(0, 0, 0, 1);

  /* state (geometry) alone still matches ... */
  REQUIRE(a->identicalInBB(*b, false));
  /* ... but with includeColors == true (the default), it does not */
  REQUIRE_FALSE(a->identicalInBB(*b, true));
  REQUIRE_FALSE(a->identicalInBB(*b));
}

TEST_CASE("voxel: copying preserves the name", "[voxel]") {
  GridType gt(GridKind::Bricks);

  std::unique_ptr<Voxel> original = fromLayers(gt, {
    { "#." },
  });
  original->setName("original shape");

  // clone() is the only way to copy a voxel space (the original had a
  // reference and a pointer copy constructor, both reached through
  // gridType_c::getVoxel)
  std::unique_ptr<Voxel> copy = original->clone();
  REQUIRE(copy->getName() == "original shape");
}

TEST_CASE("voxel: hasInitialHotspot says whether initHotspot would move it", "[voxel]") {
  // new (the stage 5 audit): the solve session resets only hotspots that
  // initHotspot() would move; on the sphere grid that place is the sphere
  // nearest the origin, not the origin
  GridType bricks(GridKind::Bricks);
  std::unique_ptr<Voxel> b = makeVoxel(bricks, 3, 3, 3);
  b->setState(1, 1, 1, Voxel::kFilled);
  CHECK(b->hasInitialHotspot());
  b->setHotspot(1, 0, 0);
  CHECK_FALSE(b->hasInitialHotspot());
  b->initHotspot();
  CHECK(b->hasInitialHotspot());

  GridType spheres(GridKind::Spheres);
  std::unique_ptr<Voxel> s = makeVoxel(spheres, 3, 3, 3);
  // no sphere: initHotspot() leaves it where it is
  s->setHotspot(2, 0, 0);
  CHECK(s->hasInitialHotspot());
  s->setHotspot(0, 0, 0);
  s->setState(1, 1, 0, Voxel::kFilled);
  s->setState(2, 2, 2, Voxel::kFilled);
  CHECK_FALSE(s->hasInitialHotspot());
  s->initHotspot();
  CHECK(s->getHx() == 1);
  CHECK(s->getHy() == 1);
  CHECK(s->getHz() == 0);
  CHECK(s->hasInitialHotspot());
}

// Cleanup 17.2: set() works the bounding box out again each time, a pass
// over the space; a batch leaves it for its end.
TEST_CASE("voxel: a batch of edits works the bounding box out once, as the outermost one ends",
          "[voxel][bbox]") {
  for (GridKind t : kAllGrids) {
    INFO("grid " << toString(t));
    GridType gt(t);
    std::unique_ptr<Voxel> plain = legalShape(gt, 6, 5);
    if (!plain) {
      continue;
    }
    // the same cells set one at a time and in a batch
    std::unique_ptr<Voxel> batched = makeVoxel(gt, plain->getX(), plain->getY(), plain->getZ());
    std::unique_ptr<Voxel> single = makeVoxel(gt, plain->getX(), plain->getY(), plain->getZ());
    unsigned int last = 0;
    for (unsigned int i = 0; i < plain->getXYZ(); i++) {
      if (!plain->isEmpty(i)) {
        single->setState(i, Voxel::kFilled);
        single->setColor(i, 3);
        last = i;
      }
    }
    // a cell emptied and filled again has lost its color, in a batch too
    single->setState(last, Voxel::kEmpty);
    single->setState(last, Voxel::kFilled);
    single->setState(last, Voxel::kEmpty);
    {
      const Voxel::BatchEdit outer(*batched);
      {
        const Voxel::BatchEdit inner(*batched);
        for (unsigned int i = 0; i < plain->getXYZ(); i++) {
          if (!plain->isEmpty(i)) {
            batched->setState(i, Voxel::kFilled);
            batched->setColor(i, 3);
          }
        }
      }
      // the inner batch ended inside another: nothing is worked out yet
      CHECK(batched->boundX2() == 0);
      CHECK(batched->boundY2() == 0);
      CHECK(batched->boundZ2() == 0);
      batched->setState(last, Voxel::kEmpty);
      CHECK(batched->getColor(last) == 0);
      batched->setState(last, Voxel::kFilled);
      CHECK(batched->getColor(last) == 0);
      batched->setState(last, Voxel::kEmpty);
    }
    CHECK(batched->getColor(last) == 0);
    CHECK(*batched == *single);
    CHECK(batched->boundX1() == single->boundX1());
    CHECK(batched->boundX2() == single->boundX2());
    CHECK(batched->boundY1() == single->boundY1());
    CHECK(batched->boundY2() == single->boundY2());
    CHECK(batched->boundZ1() == single->boundZ1());
    CHECK(batched->boundZ2() == single->boundZ2());
    // and a set after the batch works it out at once again
    batched->setState(last, Voxel::kFilled);
    single->setState(last, Voxel::kFilled);
    CHECK(batched->boundX2() == single->boundX2());
    CHECK(batched->boundY2() == single->boundY2());
    CHECK(batched->boundZ2() == single->boundZ2());

    // a batch without an edit asks for nothing: the box and the cached
    // transformations stay (Fill holes with no hole to fill is one)
    int hx = 0;
    int hy = 0;
    int hz = 0;
    const bool turns = batched->getHotspot(1, &hx, &hy, &hz);
    const unsigned int x2 = batched->boundX2();
    { const Voxel::BatchEdit none(*batched); }
    CHECK(batched->boundX2() == x2);
    int kx = 0;
    int ky = 0;
    int kz = 0;
    CHECK(batched->getHotspot(1, &kx, &ky, &kz) == turns);
    CHECK((kx == hx && ky == hy && kz == hz));

    // A new empty space has its box inside out; the pass makes an empty
    // shape's all zero. A batch for a shape being made does the pass
    // whatever was set (the readers did, before they had the batch).
    std::unique_ptr<Voxel> made = makeVoxel(gt, 3, 2, 4);
    CHECK(made->boundX1() == 2);
    CHECK(made->boundZ1() == 3);
    { const Voxel::BatchEdit none(*made); }
    CHECK(made->boundX1() == 2);
    { const Voxel::BatchEdit always(*made, Voxel::BatchEdit::Box::Always); }
    CHECK(made->boundX1() == 0);
    CHECK(made->boundY1() == 0);
    CHECK(made->boundZ1() == 0);
    CHECK(made->boundZ2() == 0);
  }
}

TEST_CASE("voxel: clearMarks drops every start and goal mark", "[voxel]") {
  GridType gt(GridKind::Sliding);
  std::unique_ptr<Voxel> v = gt.makeVoxel(4, 3, 1, Voxel::kFilled);
  // clearing a mark of a shape without marks makes none
  v->setStartPiece(2, 0);
  v->setGoalPiece(2, 0);
  CHECK_FALSE(v->hasStartPieces());
  CHECK_FALSE(v->hasGoalPieces());
  const std::unique_ptr<Voxel> bare = v->clone();

  v->setStartPiece(1, 2);
  v->setStartPiece(7, 1);
  v->setGoalPiece(11, 2);
  CHECK(v->hasStartPieces());
  CHECK(v->hasGoalPieces());
  CHECK_FALSE(*v == *bare);
  v->clearMarks();
  CHECK_FALSE(v->hasStartPieces());
  CHECK_FALSE(v->hasGoalPieces());
  for (unsigned int i = 0; i < v->getXYZ(); i++) {
    CHECK(v->getStartPiece(i) == 0);
    CHECK(v->getGoalPiece(i) == 0);
  }
  CHECK(*v == *bare);
}

// A shape taken into another puzzle (a merge of two files) has that
// puzzle's colors.
TEST_CASE("voxel: remapColors numbers the cells' colors by another list", "[voxel][merge]") {
  GridType gt(GridKind::Bricks);
  std::unique_ptr<Voxel> v = makeVoxel(gt, 4, 1, 1);
  v->setState(0, Voxel::kFilled);
  v->setColor(0, 1);
  v->setState(1, Voxel::kVariable);
  v->setColor(1, 3);
  v->setState(2, Voxel::kFilled);  // neutral
  // (cell 3 is empty: it has no color)
  const std::unique_ptr<Voxel> before = v->clone();

  // color 2 is on no cell: it needs no place
  const std::vector<unsigned int> map = {4, 0xFFFFFFFF, 0};
  REQUIRE(v->remapColors(map));
  CHECK(v->getColor(0) == 5);
  CHECK(v->getColor(1) == 1);
  CHECK(v->getColor(2) == 0);
  CHECK(v->getColor(3) == 0);
  CHECK(v->getState(0) == Voxel::kFilled);
  CHECK(v->getState(1) == Voxel::kVariable);

  // a cell's color without a place, a map too short, a place past the 63rd
  // color: refused, nothing changed
  for (const std::vector<unsigned int>& bad :
       {std::vector<unsigned int>{0xFFFFFFFF, 1, 2}, std::vector<unsigned int>{0, 1},
        std::vector<unsigned int>{0, 1, 63}}) {
    std::unique_ptr<Voxel> copy = before->clone();
    CHECK_FALSE(copy->remapColors(bad));
    CHECK(*copy == *before);
  }
  // the 63rd color is the last
  std::unique_ptr<Voxel> last = before->clone();
  REQUIRE(last->remapColors(std::vector<unsigned int>{62, 1, 2}));
  CHECK(last->getColor(0) == 63);
  // the same numbers: the same shape
  std::unique_ptr<Voxel> same = before->clone();
  REQUIRE(same->remapColors(std::vector<unsigned int>{0, 1, 2}));
  CHECK(*same == *before);
}
