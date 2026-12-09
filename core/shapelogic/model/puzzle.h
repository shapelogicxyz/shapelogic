// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The puzzle: its grid, shapes, constraint colors, problems and comment.
/// Ported from src/lib/puzzle.{h,cpp} (reading and writing files lives in
/// shapelogic/io), with the stacking rod sets.

#include "shapelogic/base/assert.h"
#include "shapelogic/base/clone_ptr.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle_image.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/model/tilted_tray.h"
#include "shapelogic/model/xml_element.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace sl {

/// An RGB color.
struct Rgb {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  bool operator==(const Rgb&) const = default;
};

/// A puzzle. A value type: copying it copies everything, solutions included.
///
/// Shapes are referred to by their index; problems refer to shapes by index
/// too, so removing or exchanging shapes goes through the puzzle, which
/// updates every problem.
class Puzzle {
 public:
  /// The most constraint colors (color 0 is "none").
  static constexpr unsigned int kMaxColors = 63;

  /// An empty puzzle on grid `gt`; a stacking puzzle gets the default rod
  /// set.
  explicit Puzzle(GridType gt = GridType{});

  [[nodiscard]] const GridType& getGridType() const { return gt_; }

  // ---- shapes ---------------------------------------------------------------

  /// Adds a shape (of this puzzle's grid); returns its index. A shape
  /// without a uid gets one (Voxel::getUid); one with a uid keeps it, so a
  /// copy of a shape must renew it to be a shape of its own.
  unsigned int addShape(std::unique_ptr<Voxel> p);
  /// Adds an empty shape of the given size; returns its index.
  unsigned int addShape(unsigned int sx, unsigned int sy, unsigned int sz);
  [[nodiscard]] unsigned int getNumberOfShapes() const {
    return static_cast<unsigned int>(shapes_.size());
  }
  [[nodiscard]] const Voxel& getShape(unsigned int idx) const {
    SL_ASSERT(idx < shapes_.size());
    return *shapes_[idx];
  }
  [[nodiscard]] Voxel& getShape(unsigned int idx) {
    SL_ASSERT(idx < shapes_.size());
    return *shapes_[idx];
  }
  /// Removes a shape; the problems drop it and renumber the shapes above it.
  void removeShape(unsigned int idx);
  /// Swaps two shapes; the problems follow.
  void exchangeShapes(unsigned int s1, unsigned int s2);
  /// Puts `v` in place of the voxel space of shape `idx` and returns the old
  /// one; the problems are not touched (an undo restores a shape this way).
  std::unique_ptr<Voxel> replaceShape(unsigned int idx, std::unique_ptr<Voxel> v);

  // ---- constraint colors -----------------------------------------------------

  /// Adds a color; returns its 0-based index (color number index+1).
  unsigned int addColor(std::uint8_t r, std::uint8_t g, std::uint8_t b);
  /// Removes color number `col` (1-based, as in cells and color rules):
  /// cells of that color become neutral, higher colors move down, and the
  /// problems' color rules follow. Solutions that no longer hold stay.
  void removeColor(unsigned int col);
  /// Changes the color with 0-based index `idx`.
  void changeColor(unsigned int idx, std::uint8_t r, std::uint8_t g, std::uint8_t b);
  /// The color with 0-based index `idx`.
  [[nodiscard]] Rgb getColor(unsigned int idx) const;
  /// The number of colors.
  [[nodiscard]] unsigned int colorNumber() const {
    return static_cast<unsigned int>(colors_.size());
  }

  // ---- problems ---------------------------------------------------------------

  /// Adds an empty problem with a new uid; returns its index.
  unsigned int addProblem();
  /// Adds a copy of a problem's definition (Problem::copyDefinition, a new
  /// uid); shape ids this puzzle does not have are dropped.
  unsigned int addProblem(const Problem& prob);
  /// Adds the problem as it is, solutions, uid and all (a file's, or one
  /// an undo brings back); returns its index.
  unsigned int appendProblem(Problem prob);
  [[nodiscard]] unsigned int getNumberOfProblems() const {
    return static_cast<unsigned int>(problems_.size());
  }
  [[nodiscard]] const Problem& getProblem(unsigned int p) const {
    SL_ASSERT(p < problems_.size());
    return *problems_[p];
  }
  [[nodiscard]] Problem& getProblem(unsigned int p) {
    SL_ASSERT(p < problems_.size());
    return *problems_[p];
  }
  void removeProblem(unsigned int p);
  void exchangeProblems(unsigned int p1, unsigned int p2);

  // ---- stacking rod sets ------------------------------------------------------

  /// Adds a rod set (a board of a stacking puzzle); returns its index.
  unsigned int addRodSet(const stacking::RodSet& set);
  /// Adds a rod set with the default rules.
  unsigned int addRodSet() { return addRodSet(stacking::RodSet{}); }
  /// Removes a rod set; the problems on it have none after, those on later
  /// ones follow the renumbering.
  void removeRodSet(unsigned int idx);
  /// Swaps two rod sets; the problems follow.
  void exchangeRodSets(unsigned int a, unsigned int b);
  [[nodiscard]] unsigned int rodSetCount() const {
    return static_cast<unsigned int>(rodSets_.size());
  }
  [[nodiscard]] const stacking::RodSet& getRodSet(unsigned int idx) const {
    SL_ASSERT(idx < rodSets_.size());
    return rodSets_[idx];
  }
  [[nodiscard]] stacking::RodSet& getRodSet(unsigned int idx) {
    SL_ASSERT(idx < rodSets_.size());
    return rodSets_[idx];
  }

  // ---- the tilted tray (decision 0045) ----------------------------------------

  /// The tray of a Tilted Square puzzle; none on any other puzzle. Only a
  /// cube-grid (Bricks) puzzle has one.
  [[nodiscard]] const std::optional<tilted::Tray>& tray() const { return tray_; }
  /// Sets the tray (valid(), on the Bricks grid) or, with nullopt, takes it
  /// away. The shapes are not touched: the board is made from the tray by
  /// the document.
  void setTray(std::optional<tilted::Tray> tray);

  // ---- pictures (decision 0038) ------------------------------------------------

  /// Adds a picture (bytes checked by sniffImage()); returns its id, that of
  /// an equal picture already here when there is one. Pictures stay while
  /// the puzzle is open, used or not (undo steps may refer to them); the
  /// file keeps only those a shape shows.
  unsigned int addImage(const ImageInfo& info, std::string bytes);
  /// The picture with id `id`, or null.
  [[nodiscard]] const PuzzleImage* findImage(int id) const;
  [[nodiscard]] const std::vector<PuzzleImage>& images() const { return images_; }
  /// True when some shape shows picture `id`.
  [[nodiscard]] bool imageUsed(unsigned int id) const;

  // ---- comment ----------------------------------------------------------------

  [[nodiscard]] const std::string& getComment() const { return comment_; }
  void setComment(const std::string& com) { comment_ = com; }
  /// True when the comment should be shown when the puzzle is opened.
  [[nodiscard]] bool getCommentPopup() const { return commentPopup_; }
  void setCommentPopup(bool val) { commentPopup_ = val; }

  /// File content of the puzzle element this version does not model.
  [[nodiscard]] const PreservedXml& preserved() const { return preserved_; }
  [[nodiscard]] PreservedXml& preserved() { return preserved_; }

 private:
  friend struct PuzzleFileAccess;  // the .xmpuzzle reader (shapelogic/io)

  GridType gt_;
  std::vector<ClonePtr<Voxel>> shapes_;
  /// Each problem stays where it is while others are added (a solve
  /// holds its problem by reference, decision 0011).
  std::vector<ClonePtr<Problem>> problems_;
  /// The boards of a stacking puzzle; empty on other grids.
  std::vector<stacking::RodSet> rodSets_;
  /// The tray of a Tilted Square puzzle (decision 0045).
  std::optional<tilted::Tray> tray_;
  /// red in the lowest byte, then green, then blue
  std::vector<std::uint32_t> colors_;
  std::vector<PuzzleImage> images_;
  std::string comment_;
  bool commentPopup_ = false;
  PreservedXml preserved_;
};

}  // namespace sl
