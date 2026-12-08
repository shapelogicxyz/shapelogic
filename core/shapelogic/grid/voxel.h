// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// A voxel space: a 3D box of cells on one of the grids, with the editing
/// and transformation operations shared by all grids.
/// Ported from src/lib/voxel.{h,cpp} (meshes come in stage 6, XML reading
/// and writing lives in shapelogic/io).

#include "shapelogic/base/assert.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/shape_image.h"
#include "shapelogic/grid/tray_border.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/grid/types.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sl {

/// One voxel space. Abstract: each grid derives its own class, which knows
/// how cells neighbor each other and how the grid rotates. Make one with
/// GridType::makeVoxel() and copy it with clone().
///
/// A cell holds a state (kEmpty, kFilled, kVariable) and a color (0..63),
/// packed into one VoxelType; result spaces of assemblies use the whole
/// byte as a piece number.
///
/// The space is indexed `x + sx*(y + sy*z)`. Coordinates on some grids are
/// only valid on a subset of positions (validCoordinate()).
///
/// Caches: the symmetry group and the hotspot/bounding box of every
/// transformation are computed lazily by const member functions. A Voxel is
/// therefore not safe to read from several threads at once until
/// warmCaches() has been called (stage 3 does that before sharing shapes).
class Voxel {
 public:
  /// Cell states (the low two bits of a cell).
  static constexpr int kEmpty = 0;
  static constexpr int kFilled = 1;
  static constexpr int kVariable = 2;

  /// What actionOnSpace() does to the cells it selects.
  enum class Action {
    Fixed,     ///< make the cells filled
    Variable,  ///< make the cells variable
    Decolor,   ///< remove their color
  };

  virtual ~Voxel();
  Voxel& operator=(const Voxel&) = delete;

  /// A deep copy, of the same grid class.
  [[nodiscard]] virtual std::unique_ptr<Voxel> clone() const = 0;

  // ---- size and indexing --------------------------------------------------

  [[nodiscard]] unsigned int getX() const { return sx_; }  ///< x size
  [[nodiscard]] unsigned int getY() const { return sy_; }  ///< y size
  [[nodiscard]] unsigned int getZ() const { return sz_; }  ///< z size
  /// The number of cells, getX()*getY()*getZ().
  [[nodiscard]] unsigned int getXYZ() const { return voxels_; }

  /// The grid of this space.
  [[nodiscard]] const GridType& getGridType() const { return gt_; }

  /// The largest of the three sizes.
  [[nodiscard]] unsigned int getBiggestDimension() const;

  /// The index of a cell.
  [[nodiscard]] unsigned int getIndex(unsigned int x, unsigned int y, unsigned int z) const {
    SL_ASSERT(x < sx_ && y < sy_ && z < sz_);
    return x + sx_ * (y + sy_ * z);
  }

  /// The coordinates of an index; false when the index is past the end.
  bool indexToXYZ(unsigned int index, unsigned int* x, unsigned int* y, unsigned int* z) const;

  // ---- raw cell access ----------------------------------------------------

  /// The cell value at a position.
  [[nodiscard]] VoxelType get(unsigned int x, unsigned int y, unsigned int z) const {
    return space_[getIndex(x, y, z)];
  }
  /// Like get(), but kEmpty for positions outside the space.
  [[nodiscard]] VoxelType get2(int x, int y, int z) const {
    if (x >= 0 && y >= 0 && z >= 0 && static_cast<long>(x) < static_cast<long>(sx_) &&
        static_cast<long>(y) < static_cast<long>(sy_) &&
        static_cast<long>(z) < static_cast<long>(sz_)) {
      return space_[getIndex(static_cast<unsigned int>(x), static_cast<unsigned int>(y),
                             static_cast<unsigned int>(z))];
    }
    return kEmpty;
  }
  /// The cell value at an index.
  [[nodiscard]] VoxelType get(unsigned int p) const {
    SL_ASSERT(p < voxels_);
    return space_[p];
  }

  /// Every cell value, by index: for what reads them all at once (the
  /// hash of a shape's cells, app/unsaved_changes.cpp).
  [[nodiscard]] std::span<const VoxelType> cells() const { return space_; }

  /// Sets a cell. An emptied cell loses its goal mark, and a cell that was
  /// empty does not get an old goal mark back.
  void set(unsigned int x, unsigned int y, unsigned int z, VoxelType val) {
    set(getIndex(x, y, z), val);
  }
  /// Sets the cell at an index.
  void set(unsigned int p, VoxelType val);
  /// Sets every cell.
  void setAll(VoxelType val);

  /// The number of cells whose whole value is `val`.
  [[nodiscard]] unsigned int count(VoxelType val) const;

  /// True when a face neighbor (in the cube sense, the six directions) of
  /// cell `p` has value `val`.
  [[nodiscard]] bool neighbor(unsigned int p, VoxelType val) const;

  // ---- state and color ---------------------------------------------------

  [[nodiscard]] int getState(unsigned int x, unsigned int y, unsigned int z) const {
    return get(x, y, z) & 0x3;
  }
  [[nodiscard]] int getState2(int x, int y, int z) const { return get2(x, y, z) & 0x3; }
  [[nodiscard]] int getState(unsigned int i) const { return get(i) & 0x3; }
  [[nodiscard]] unsigned int getColor(unsigned int x, unsigned int y, unsigned int z) const {
    return static_cast<unsigned int>(get(x, y, z) >> 2);
  }
  [[nodiscard]] unsigned int getColor2(int x, int y, int z) const {
    return static_cast<unsigned int>(get2(x, y, z) >> 2);
  }
  [[nodiscard]] unsigned int getColor(unsigned int i) const {
    return static_cast<unsigned int>(get(i) >> 2);
  }

  [[nodiscard]] bool isEmpty(unsigned int x, unsigned int y, unsigned int z) const {
    return getState(x, y, z) == kEmpty;
  }
  [[nodiscard]] bool isEmpty2(int x, int y, int z) const { return getState2(x, y, z) == kEmpty; }
  [[nodiscard]] bool isEmpty(unsigned int i) const { return getState(i) == kEmpty; }
  [[nodiscard]] bool isFilled(unsigned int x, unsigned int y, unsigned int z) const {
    return getState(x, y, z) == kFilled;
  }
  [[nodiscard]] bool isFilled2(int x, int y, int z) const { return getState2(x, y, z) == kFilled; }
  [[nodiscard]] bool isFilled(unsigned int i) const { return getState(i) == kFilled; }
  [[nodiscard]] bool isVariable(unsigned int x, unsigned int y, unsigned int z) const {
    return getState(x, y, z) == kVariable;
  }
  [[nodiscard]] bool isVariable2(int x, int y, int z) const {
    return getState2(x, y, z) == kVariable;
  }
  [[nodiscard]] bool isVariable(unsigned int i) const { return getState(i) == kVariable; }

  /// Sets the state of a cell, keeping its color.
  void setState(unsigned int x, unsigned int y, unsigned int z, int state) {
    setState(getIndex(x, y, z), state);
  }
  void setState(unsigned int i, int state) {
    set(i, static_cast<VoxelType>((get(i) & ~0x3) | state));
  }
  /// Sets the color of a cell (0..63), keeping its state.
  void setColor(unsigned int x, unsigned int y, unsigned int z, unsigned int color) {
    setColor(getIndex(x, y, z), color);
  }
  void setColor(unsigned int i, unsigned int color) {
    SL_ASSERT(color < 64);
    set(i, static_cast<VoxelType>((get(i) & 0x3u) | color << 2));
  }

  /// Numbers the cells' colors as another list of colors has them (a shape
  /// taken into another puzzle): color c (1 is the first) becomes map[c - 1]
  /// + 1; neutral cells stay neutral (an empty cell has no color). False,
  /// with nothing changed, when a cell's color has no
  /// entry (it is past the map, or its entry is 0xFFFFFFFF or past the
  /// 63rd color).
  [[nodiscard]] bool remapColors(std::span<const unsigned int> map);

  /// The number of cells in a state, whatever their color.
  [[nodiscard]] unsigned int countState(int state) const;

  // ---- start and goal marks (sliding puzzles) -----------------------------
  // A tray cell may be the start of a piece and the goal of one (shape
  // index + 1), apart from its color, which is the user's restriction
  // color as on every grid. The marks follow the cells through every
  // change of the shape, and go when the cell is emptied.

  /// Start mark of a cell (shape index + 1), or 0.
  [[nodiscard]] unsigned int getStartPiece(unsigned int i) const {
    return i < startPiece_.size() ? startPiece_[i] : 0;
  }
  [[nodiscard]] unsigned int getStartPiece(unsigned int x, unsigned int y, unsigned int z) const {
    return getStartPiece(getIndex(x, y, z));
  }
  /// Sets a start mark; clearing the last one drops the marks altogether.
  void setStartPiece(unsigned int i, unsigned int pieceId);
  void setStartPiece(unsigned int x, unsigned int y, unsigned int z, unsigned int pieceId) {
    setStartPiece(getIndex(x, y, z), pieceId);
  }
  /// True when any cell has a start mark.
  [[nodiscard]] bool hasStartPieces() const;

  /// Goal-piece mark of a cell (shape index + 1), or 0.
  [[nodiscard]] unsigned int getGoalPiece(unsigned int i) const {
    return i < goalPiece_.size() ? goalPiece_[i] : 0;
  }
  [[nodiscard]] unsigned int getGoalPiece(unsigned int x, unsigned int y, unsigned int z) const {
    return getGoalPiece(getIndex(x, y, z));
  }
  /// Sets a goal mark; clearing the last one drops the marks altogether.
  void setGoalPiece(unsigned int i, unsigned int pieceId);
  void setGoalPiece(unsigned int x, unsigned int y, unsigned int z, unsigned int pieceId) {
    setGoalPiece(getIndex(x, y, z), pieceId);
  }
  /// True when any cell has a goal mark.
  [[nodiscard]] bool hasGoalPieces() const;
  /// Drops every start and goal mark, in one pass.
  void clearMarks() {
    startPiece_.clear();
    goalPiece_.clear();
  }

  // ---- bounding box -------------------------------------------------------

  /// The box around the non-empty cells (all 0 for an empty space).
  [[nodiscard]] unsigned int boundX1() const { return bx1_; }
  [[nodiscard]] unsigned int boundX2() const { return bx2_; }
  [[nodiscard]] unsigned int boundY1() const { return by1_; }
  [[nodiscard]] unsigned int boundY2() const { return by2_; }
  [[nodiscard]] unsigned int boundZ1() const { return bz1_; }
  [[nodiscard]] unsigned int boundZ2() const { return bz2_; }

  /// A batch of edits. set() works the bounding box out again each time, a
  /// pass over the whole space; while a BatchEdit of the shape lives it
  /// does not, and the outermost one does it once as it goes, when an edit
  /// asked for it (one inside another changes nothing, and a batch without
  /// an edit leaves the box as it was, as no edit does). The cells are at
  /// every moment what edits one at a time make them; the box, and the
  /// hotspots and boxes of the transformations, are right after the batch:
  /// read them then, and do not copy the shape inside one. Every loop of
  /// set, setState or setColor runs inside one.
  class BatchEdit {
   public:
    /// When the box is worked out as the batch ends.
    enum class Box : std::uint8_t {
      WhenEdited,  ///< when an edit asked for it
      /// Whatever was set: for a shape that is being made (a new empty
      /// space's box is not an empty shape's: the constructor leaves it
      /// inside out, the pass makes it all zero).
      Always,
    };

    explicit BatchEdit(Voxel& v, Box box = Box::WhenEdited)
        : v_(v), outermost_(v.doRecalc_) {
      v.doRecalc_ = false;
      if (box == Box::Always) {
        v.recalcSkipped_ = true;
      }
    }
    ~BatchEdit() {
      if (outermost_) {
        v_.doRecalc_ = true;
        if (v_.recalcSkipped_) {
          v_.recalcSkipped_ = false;
          v_.recalcBoundingBox();
        }
      }
    }
    BatchEdit(const BatchEdit&) = delete;
    BatchEdit& operator=(const BatchEdit&) = delete;

   private:
    Voxel& v_;
    bool outermost_;
  };

  /// The bounding box of the space after transformation `trans`; false when
  /// the transformation is not possible for this shape. Null pointers are
  /// not written.
  bool getBoundingBox(unsigned char trans, int* x1, int* y1, int* z1, int* x2 = nullptr,
                      int* y2 = nullptr, int* z2 = nullptr) const {
    const int* e = transformCacheEntry(trans);
    if (e[3] == kCacheNotDef) {
      return false;
    }
    if (x1) {
      *x1 = e[3];
    }
    if (x2) {
      *x2 = e[4];
    }
    if (y1) {
      *y1 = e[5];
    }
    if (y2) {
      *y2 = e[6];
    }
    if (z1) {
      *z1 = e[7];
    }
    if (z2) {
      *z2 = e[8];
    }
    return true;
  }

  // ---- comparison ---------------------------------------------------------

  /// Same size, same cells, same goal marks.
  bool operator==(const Voxel& op) const;

  /// Same content within the bounding boxes. Grids with a super-grid also
  /// require the same alignment. With `includeColors` false only states are
  /// compared.
  [[nodiscard]] virtual bool identicalInBB(const Voxel& op, bool includeColors = true) const;

  /// True when some transformation of `op` (mirrors only if `includeMirror`)
  /// is identicalInBB to this space. Slow.
  [[nodiscard]] bool identicalWithRots(const Voxel& op, bool includeMirror,
                                       bool includeColors) const;

  /// The mirroring transformation that turns this space into `op`, or 0 when
  /// there is none.
  [[nodiscard]] unsigned char getMirrorTransform(const Voxel& op) const;

  // ---- geometry, per grid -------------------------------------------------

  /// The neighbor number `idx` of cell (x, y, z) of kind `typ` (0 = face,
  /// 1 = edge, 2 = corner). False when there is no neighbor `idx`.
  virtual bool getNeighbor(unsigned int idx, unsigned int typ, int x, int y, int z, int* xn,
                           int* yn, int* zn) const = 0;

  /// Transforms a point around the origin. On the triangular grid this is
  /// not linear (a parity-dependent offset is folded in); use
  /// getTransformMatrix() for the geometric rotation.
  virtual void transformPoint(int* x, int* y, int* z, unsigned int trans) const = 0;

  /// The 3x3 rotation/mirror matrix of a transformation, row major, in the
  /// grid's own orthonormal frame.
  virtual void getTransformMatrix(unsigned int trans, double m[9]) const = 0;

  /// Rotates/mirrors the space in place. Returns false, leaving the space
  /// unchanged, when the transformation is not possible for this shape
  /// (only on the sphere grid).
  virtual bool transform(unsigned int nr) = 0;

  /// True for coordinates that are cells of the grid (e.g. spheres need an
  /// even x+y+z).
  [[nodiscard]] virtual bool validCoordinate(int x, int y, int z) const = 0;

  /// True when a shape placed with its origin at (x, y, z) stays aligned with
  /// the grid (the position has the same cell type as (0, 0, 0)).
  [[nodiscard]] virtual bool onGrid(int x, int y, int z) const = 0;

  // ---- editing ------------------------------------------------------------

  /// Shifts the content; cells that leave the space are lost, new cells get
  /// `filler`. The size stays.
  void translate(int dx, int dy, int dz, VoxelType filler);

  /// Shrinks the space to the bounding box (keeping super-grid alignment).
  virtual void minimizePiece();

  /// Changes the size, keeping the low corner; new cells get `filler`.
  void resize(unsigned int nsx, unsigned int nsy, unsigned int nsz, VoxelType filler);

  /// Grows and shifts the space so that (px, py, pz) is inside it, and
  /// updates the point to its new coordinates. This one is the cube
  /// grid's, which any shift keeps the cells' look on (the hexagonal grid
  /// uses it too); the other grids shift by their lattice's steps.
  virtual void resizeInclude(int& px, int& py, int& pz);

  /// Scales every cell up by `amount`; with `grid` only the outer edges are
  /// kept. Grids that cannot scale (spheres) do nothing.
  virtual void scale(unsigned int amount, bool grid = false);

  /// Whether the shape can be scaled down by `by`; with `action` it is.
  virtual bool scaleDown(unsigned char by, bool action);

  /// True when the cells selected by `inverse`/`value` form one group
  /// connected through faces (`type` 0), edges (1) or corners (2). The
  /// outside counts as one group; `outsideZ` false keeps it out of z (for
  /// flat pieces).
  [[nodiscard]] bool connected(char type, bool inverse, VoxelType value,
                               bool outsideZ = true) const;

  /// Fills the empty cells that are completely enclosed.
  void fillHoles(char type);

  /// Applies `action` to the inner cells (all face neighbors non-empty) or
  /// to the outer ones.
  void actionOnSpace(Action action, bool inside);

  // ---- symmetry -----------------------------------------------------------

  /// The symmetry group of the space in its current orientation (cached).
  [[nodiscard]] Symmetry selfSymmetries() const {
    if (isSymmetryInvalid(symmetries_)) {
      calculateSelfSymmetries();
    }
    return symmetries_;
  }

  /// The smallest transformation that gives the same look as `trans`.
  [[nodiscard]] unsigned char normalizeTransformation(unsigned char trans) const {
    return gt_.getSymmetries().minimizeTransformation(selfSymmetries(), trans);
  }

  /// Computes the symmetry and every transformation's hotspot and bounding
  /// box now, so the const queries no longer write to the caches.
  void warmCaches() const;

  // ---- hotspot, name and other properties --------------------------------

  /// The hotspot: the point a piece is placed by, carried along by
  /// transformations.
  [[nodiscard]] int getHx() const { return hx_; }
  [[nodiscard]] int getHy() const { return hy_; }
  [[nodiscard]] int getHz() const { return hz_; }
  void setHotspot(int x, int y, int z);

  /// Puts the hotspot where it stays valid under all transformations
  /// (the origin, except on the sphere grid).
  virtual void initHotspot();

  /// True when the hotspot is where initHotspot() would put it, so that
  /// calling it would change nothing (and need not drop the caches).
  [[nodiscard]] virtual bool hasInitialHotspot() const;

  /// The hotspot after transformation `trans`; false when the transformation
  /// is not possible for this shape.
  bool getHotspot(unsigned char trans, int* x, int* y, int* z) const {
    SL_ASSERT(x && y && z);
    const int* e = transformCacheEntry(trans);
    if (e[0] == kCacheNotDef) {
      return false;
    }
    *x = e[0];
    *y = e[1];
    *z = e[2];
    return true;
  }

  [[nodiscard]] const std::string& getName() const { return name_; }
  void setName(const std::string& n) { name_ = n; }

  /// What names this shape for good, as a problem's uid names it (decision
  /// 0044, amended): kept through edits, moves, undo and saves, and by a
  /// copy of the file, so that two copies of one file can tell their shapes
  /// apart and match them. 0 only for a space no puzzle holds yet
  /// (Puzzle::addShape gives a shape without one a uid).
  [[nodiscard]] std::uint64_t getUid() const { return uid_; }
  /// Gives the shape a new uid (64 random bits, never 0): a new shape, or
  /// a copy that is a shape of its own (Duplicate).
  void renewUid();
  /// Sets the uid: the file reader's, which keeps the one a file holds or
  /// makes one from the shape's place and content (io).
  void setUid(std::uint64_t uid) { uid_ = uid; }

  /// The digests of the shape's content at its earlier saves, newest first
  /// (at most io::kMaxHistory): each a state the shape was saved in before
  /// it changed (Document::save). What a later merge of two copies tells a
  /// change made in one copy from a change made in both by.
  [[nodiscard]] const std::vector<std::uint64_t>& getHistory() const { return history_; }
  void setHistory(std::vector<std::uint64_t> history) { history_ = std::move(history); }

  /// The weight the disassembler uses to decide which group of pieces moves.
  [[nodiscard]] int getWeight() const { return weight_; }
  void setWeight(int w) { weight_ = w; }

  /// Stacking disc radius, 0 when the shape is not a disc (stacking puzzles,
  /// kept so files round-trip).
  [[nodiscard]] unsigned int getDiskSize() const { return diskSize_; }
  void setDiskSize(unsigned int s) { diskSize_ = s; }

  /// The shape's own color, 0xRRGGBB, or -1 for the color of its number.
  [[nodiscard]] int getShapeColor() const { return shapeColor_; }
  void setShapeColor(int c) { shapeColor_ = c; }

  /// The pictures on the shape's top faces (sliding puzzles, decisions
  /// 0038 and 0047), the bottom one first; none when empty. They follow
  /// the cells when they move.
  [[nodiscard]] const ShapeImages& getImages() const { return images_; }
  void setImages(ShapeImages images) { images_ = std::move(images); }
  /// The bottom picture; its id is -1 when there is none.
  [[nodiscard]] ShapeImage getImage() const { return bottomImage(images_); }
  /// One picture, in place of all (none when it is not present).
  void setImage(const ShapeImage& image) {
    images_.clear();
    if (image.present()) {
      images_.push_back(image);
    }
  }

  /// The border of the tray this shape is the board of (sliding puzzles,
  /// decision 0046). Its picture's turn follows the cells when they turn.
  [[nodiscard]] const TrayBorder& getBorder() const { return border_; }
  void setBorder(const TrayBorder& border) { border_ = border; }

  /// Attributes of the shape's file element that this version does not know
  /// (name, value), written back unchanged (decision 0006).
  [[nodiscard]] const std::vector<std::pair<std::string, std::string>>& getExtraAttributes() const {
    return extraAttributes_;
  }
  void setExtraAttributes(std::vector<std::pair<std::string, std::string>> a) {
    extraAttributes_ = std::move(a);
  }

 protected:
  Voxel(unsigned int x, unsigned int y, unsigned int z, GridType gt, VoxelType init);
  Voxel(const Voxel&);

  /// Updates the bounding box, clears the color and marks of empty cells,
  /// and drops the transformation cache; inside a BatchEdit, left for its
  /// end.
  void recalcBoundingBox();

  /// Marks the symmetry as unknown.
  void invalidateSymmetry() { symmetries_ = kSymmetryInvalid; }

  /// The transform of the new grids (hexagonal and cairo), whose turned
  /// cells need not fill a box: each filled cell goes to turn(x, y, z) (a
  /// cell with members x, y and z), into the box of the turned cells, which
  /// fit(low, size) may move or widen (std::array<int, 3> of the low
  /// corner, std::array<unsigned int, 3> of the sizes); the marks and the
  /// hotspot go with the cells. An empty space stays as it is.
  template <class Turn, class Fit>
  void rebuildTurned(Turn turn, Fit fit);

  /// Drops the cached hotspots and bounding boxes of all transformations.
  void invalidateTransformCache();

  // The space, shared with the grid classes, which rewrite it when they
  // transform or scale.
  GridType gt_;
  unsigned int sx_;
  unsigned int sy_;
  unsigned int sz_;
  unsigned int voxels_;
  std::vector<VoxelType> space_;

  unsigned int bx1_ = 0;
  unsigned int bx2_ = 0;
  unsigned int by1_ = 0;
  unsigned int by2_ = 0;
  unsigned int bz1_ = 0;
  unsigned int bz2_ = 0;
  /// False inside a BatchEdit, where recalcBoundingBox() only notes that
  /// it was asked (recalcSkipped_).
  bool doRecalc_ = true;
  bool recalcSkipped_ = false;

  int hx_ = 0;
  int hy_ = 0;
  int hz_ = 0;

  /// The picture, moved by the grid classes with the cells.
  ShapeImages images_;
  /// The tray's border; its picture turned by the grid classes with the cells.
  TrayBorder border_;

  /// Start and goal marks per cell; each empty when the shape has none.
  std::vector<unsigned char> startPiece_;
  std::vector<unsigned char> goalPiece_;

  /// The marks of every cell carried to new cells: marks[i] is written to
  /// where(i) (negative: dropped), for the operations that rebuild space_.
  template <class Where>
  void moveMarks(std::size_t newSize, Where where) {
    for (std::vector<unsigned char>* marks : {&startPiece_, &goalPiece_}) {
      if (marks->empty()) {
        continue;
      }
      std::vector<unsigned char> moved(newSize, 0);
      for (std::size_t i = 0; i < marks->size(); i++) {
        const long ni = where(i);
        if ((*marks)[i] != 0 && ni >= 0) {
          moved[static_cast<std::size_t>(ni)] = (*marks)[i];
        }
      }
      *marks = std::move(moved);
    }
  }
  /// True when each list of marks is empty or has a mark for every cell.
  [[nodiscard]] bool marksFit() const {
    return (startPiece_.empty() || startPiece_.size() == voxels_) &&
           (goalPiece_.empty() || goalPiece_.size() == voxels_);
  }
  /// Drops the marks of cell i.
  void clearMarks(unsigned int i) {
    for (std::vector<unsigned char>* marks : {&startPiece_, &goalPiece_}) {
      if (i < marks->size()) {
        (*marks)[i] = 0;
      }
    }
  }

 private:
  /// Union-find over the cells (see connected() and fillHoles()); read the
  /// trees with unionRoot().
  void unionFind(std::vector<int>& tree, char type, bool inverse, VoxelType value,
                 bool outsideZ) const;

  /// Works out symmetries_ (selfSymmetries() keeps it).
  void calculateSelfSymmetries() const;

  /// Fills cache entry `trans` (hotspot and bounding box) if it is empty.
  void fillTransformCache(unsigned char trans) const;

  /// Cache entry `trans`, filled. Inline: the assemblers' rotation checks
  /// ask for every piece of every assembly (the cache holds an entry for
  /// each transformation of the grid, so its size bounds `trans`).
  const int* transformCacheEntry(unsigned char trans) const {
    SL_ASSERT(9 * std::size_t{trans} < bbHsCache_.size());
    const int* e = &bbHsCache_[9 * std::size_t{trans}];
    if (e[0] == kCacheUninit || e[3] == kCacheUninit) {
      fillTransformCache(trans);
    }
    return e;
  }

  /// Cache values: not worked out yet, and a transformation the shape
  /// cannot take.
  static constexpr int kCacheUninit = -30000;
  static constexpr int kCacheNotDef = -30001;

  std::string name_;
  std::uint64_t uid_ = 0;
  std::vector<std::uint64_t> history_;
  int weight_ = 1;
  unsigned int diskSize_ = 0;
  int shapeColor_ = -1;
  std::vector<std::pair<std::string, std::string>> extraAttributes_;

  mutable Symmetry symmetries_ = kSymmetryInvalid;

  /// Per transformation: hotspot x, y, z and bounding box x1, x2, y1, y2,
  /// z1, z2; see fillTransformCache().
  mutable std::vector<int> bbHsCache_;
};

template <class Turn, class Fit>
void Voxel::rebuildTurned(Turn turn, Fit fit) {
  std::array<int, 3> low{std::numeric_limits<int>::max(), std::numeric_limits<int>::max(),
                         std::numeric_limits<int>::max()};
  std::array<int, 3> high{std::numeric_limits<int>::min(), std::numeric_limits<int>::min(),
                          std::numeric_limits<int>::min()};
  bool any = false;
  unsigned int index = 0;
  for (int z = 0; z < static_cast<int>(sz_); z++) {
    for (int y = 0; y < static_cast<int>(sy_); y++) {
      for (int x = 0; x < static_cast<int>(sx_); x++) {
        if (!isEmpty(index)) {
          const auto c = turn(x, y, z);
          low = {std::min(low[0], c.x), std::min(low[1], c.y), std::min(low[2], c.z)};
          high = {std::max(high[0], c.x), std::max(high[1], c.y), std::max(high[2], c.z)};
          any = true;
        }
        index++;
      }
    }
  }
  // empty space, nothing to do
  if (!any) {
    return;
  }

  std::array<unsigned int, 3> size{static_cast<unsigned int>(high[0] - low[0] + 1),
                                   static_cast<unsigned int>(high[1] - low[1] + 1),
                                   static_cast<unsigned int>(high[2] - low[2] + 1)};
  fit(low, size);
  const auto at = [&](const auto& c) {
    SL_ASSERT(c.x >= low[0] && c.y >= low[1] && c.z >= low[2]);
    return static_cast<unsigned int>(c.x - low[0]) +
           size[0] * (static_cast<unsigned int>(c.y - low[1]) +
                      size[1] * static_cast<unsigned int>(c.z - low[2]));
  };
  const unsigned int voxelsn = size[0] * size[1] * size[2];
  std::vector<VoxelType> s(voxelsn, kEmpty);
  index = 0;
  for (int z = 0; z < static_cast<int>(sz_); z++) {
    for (int y = 0; y < static_cast<int>(sy_); y++) {
      for (int x = 0; x < static_cast<int>(sx_); x++) {
        if (!isEmpty(index)) {
          s[at(turn(x, y, z))] = space_[index];
        }
        index++;
      }
    }
  }
  // the marks of the filled cells (an empty cell has none)
  moveMarks(voxelsn, [&](std::size_t i) -> long {
    const auto u = static_cast<unsigned int>(i);
    if (isEmpty(u)) {
      return -1;
    }
    return static_cast<long>(at(turn(static_cast<int>(u % sx_), static_cast<int>((u / sx_) % sy_),
                                     static_cast<int>(u / (sx_ * sy_)))));
  });

  const auto h = turn(hx_, hy_, hz_);
  hx_ = h.x - low[0];
  hy_ = h.y - low[1];
  hz_ = h.z - low[2];

  sx_ = size[0];
  sy_ = size[1];
  sz_ = size[2];
  space_ = std::move(s);
  voxels_ = voxelsn;

  recalcBoundingBox();
  invalidateSymmetry();
}

}  // namespace sl
