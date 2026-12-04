// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The cell model of a slide search's board (internal to the slide search):
/// a board made of the cells of its grid, with blocks that fill whole cells
/// and small pieces that sit inside one cell each, and an arrangement of it
/// told as one number below 2^64, its rank (docs/SLIDE-EFFICIENCY-PLAN.md,
/// stage 5).

#include "shapelogic/grid/voxel.h"
#include "shapelogic/solve/slide_board.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace sl::sliding::detail {

// The position tables of a slide search (slide_space.h, which includes this
// file: SlideSpace keeps a cell model for its ranked keys).
struct PosTable;

// What CellModel::make reads of a search's tables (SlideSpace).
struct CellBoard {
  const std::vector<PosTable>* tables = nullptr;
  std::size_t words = 0;
  int trayW = 0;
  int trayH = 0;
  int trayD = 0;
  // The size of the grid's cells (StopGrid::size).
  int grid = 0;
  // The corner of the floor, which the cells are counted from (as
  // buildLoose counts them).
  int originX = 0;
  int originY = 0;
  // The pieces that are copies of one another (SlideSpace::copies).
  const std::vector<std::vector<unsigned int>>* copies = nullptr;
};

// A board of grid cells (optimized paths), proven from the pieces' tables
// to be made of
// - blocks: pieces that fill whole cells at every stop, one cell (a cup) or
//   several (the heart of "1 to 8 Heart"), no two of them ever in one cell;
// - small pieces: pieces that lie inside one cell at every stop, no two of
//   them ever in one cell, and in a cell with a block at one stop only (its
//   pocket's) or none;
// and of nothing else. An arrangement is then told by where the blocks
// are, which cell each small piece is in, and, for each small piece in a
// cell with no block, which of its stops there it is at. The rank numbers
// those, most significant first:
// - the places of the blocks of several cells together (a table of the
//   places they can take at once);
// - the other cells, in order, as a permutation of the blocks of one cell
//   and the empty cells (a multiset permutation, counted in lexicographic
//   order: copies of a block are one kind, and so are the empty cells);
// - each small piece's cell, in the pieces' order, a digit of base the
//   number of cells (copies in rising order of their cells);
// - for each empty cell, in order: 0 for no small piece, else 1 + the
//   place of its piece's stop among the piece's stops in that cell (its
//   loose position, decision 0031, last).
// The count of those numbers is below 2^64, or the board has no model.
//
// rank is told the pieces' positions (SlideSpace::positions) and checks
// what it relies on, so it is false rather than wrong for an arrangement
// it cannot tell; unrank gives positions back, the copies of a piece in
// any order (SlideSpace::canon makes the key).
//
// The relaxed model (SlideSettings::relaxed; make's `relaxed`): a small
// piece in a cell with no block is anywhere in that cell, so an arrangement
// is told by where the blocks are and which cell each small piece is in,
// and the rank has no digits for the empty cells. rank takes a small piece
// at any of its positions in its cell; unrank gives it its stop in the
// pocket of a block's cell, and in an empty cell its loose position there
// (decision 0031: the tables are made with loose stops) or its only stop.
// Proven from the tables besides the above: every small piece with two
// stops or more in a cell has its loose position there, and those stops
// are one move apart with nothing else in the cell (joined by steps that
// stay inside it), so that the piece moves from any of them as from one;
// and no stop of a small piece lies inside the outline of a block in a cell
// the block does not fill (a U, a C, an H or a ring round a cell), so that a
// small piece in a cell with no block is nested in none and a block carries
// only what sits in the cells it fills.
class CellModel {
 public:
  // The most cells and pieces a model has (the cells are bits of a word).
  static constexpr std::size_t kMaxCells = 64;
  static constexpr std::size_t kMaxPieces = 64;
  // The most joint places of the blocks of several cells the table holds,
  // counted over every place of each.
  static constexpr std::size_t kMaxJointSpan = std::size_t{1} << 20;
  // The most entries of the table of the stops in a block's pocket.
  static constexpr std::size_t kMaxPocketTable = std::size_t{1} << 24;
  // Relaxed: the most ways the small pieces in the empty cells can be
  // placed at their stops there, all the empty cells holding one (the
  // mover goes through them one by one: SlideMover::relaxedAt).
  static constexpr std::uint64_t kMaxRelaxedPlaces = 1024;

  // What a piece is in the model.
  enum class Kind : std::uint8_t {
    Block,  // a block of one cell
    Wide,   // a block of several cells
    Small,  // a small piece
  };

  // The model of the board, or why it has none (a line for the log); with
  // `relaxed` the relaxed model (see above).
  [[nodiscard]] static std::expected<CellModel, std::string> make(const CellBoard& board,
                                                                  bool relaxed = false);

  // The rank of the arrangement with the pieces at rows[n]; none when it is
  // not one the model can tell (two blocks in one cell, a small piece in a
  // block's cell away from its pocket, a position that is no stop).
  //
  // The order of the rank's digits is relied on (relaxedOf): the stops in
  // the empty cells are its last digits, and everything above them is the
  // relaxed model's rank of the same arrangement, digit for digit (the
  // blocks' places, the permutation, the small pieces' cells: none of them
  // reads a stop inside a cell, and the tables with loose stops, which the
  // relaxed model is made over, number the cells, the blocks' places and
  // the copies as the tables without them do). A digit added below the
  // small pieces' cells must stay below them, or relaxedOf changes with it.
  [[nodiscard]] std::optional<std::uint64_t> rank(const int* rows) const;
  // Of the model that is not relaxed: the relaxed model's rank of the
  // arrangement of rank `rank` (decision 0053's follow-up), which is the
  // rank without its last digits, the stops in the empty cells: `rank`
  // divided by relaxedDivisor. Dividing keeps the order, so a sorted level
  // of ranks becomes the relaxed puzzle's sorted level in one pass, each
  // rank divided and equal neighbors dropped (relaxedLevel). On the relaxed
  // model the rank itself.
  [[nodiscard]] std::uint64_t relaxedOf(std::uint64_t rank) const { return rank / relaxedDiv_; }
  // What relaxedOf divides by: the values an empty cell's digit takes to
  // the power of the empty cells (1 on the relaxed model).
  [[nodiscard]] std::uint64_t relaxedDivisor() const { return relaxedDiv_; }
  // What the blocks of an arrangement tell of its rank: its digits above
  // the small pieces', and for each cell the place of the block in it (-1:
  // none) or the empty cell it is (-1: not one). The same whatever the
  // small pieces do, so a move of a small piece is ranked by smallRank
  // alone (SlideSpace::lift).
  struct Blocks {
    std::uint64_t top = 0;
    std::array<int, kMaxCells> owner{};
    std::array<int, kMaxCells> emptyAt{};
  };
  // The blocks' part of the rank of the arrangement at rows[n]; false when
  // rank would be none for the blocks' places.
  [[nodiscard]] bool blockRank(const int* rows, Blocks& out) const;
  // The rank of the arrangement at rows[n] whose blocks' part is `blocks`
  // (blockRank of an arrangement with the blocks where rows has them): as
  // rank, from the small pieces alone.
  [[nodiscard]] std::optional<std::uint64_t> smallRank(const Blocks& blocks, const int* rows) const;
  // The positions of the arrangement of rank r, into rows[n]; false when r
  // is the rank of none (a number read from a damaged file).
  [[nodiscard]] bool unrank(std::uint64_t r, int* rows) const;

  // How many numbers the ranks are among: every rank is below it.
  [[nodiscard]] std::uint64_t count() const { return count_; }
  // The bits a rank takes; and those it takes without the stops of the
  // small pieces in cells with no block (the relaxed model's).
  [[nodiscard]] unsigned int bits() const { return bits_; }
  [[nodiscard]] unsigned int relaxedBits() const { return relaxedBits_; }
  [[nodiscard]] std::size_t cells() const { return cells_; }
  // The cells no block fills, as many in every arrangement: the most small
  // pieces that are alone in a cell at once, so the most moves between two
  // arrangements the relaxed model tells as one.
  [[nodiscard]] std::size_t emptyCells() const { return empty_; }
  [[nodiscard]] Kind kind(unsigned int piece) const { return kind_[piece]; }
  // Whether this is the relaxed model.
  [[nodiscard]] bool relaxed() const { return relaxed_; }
  // The first of the cells piece `piece` is in at position `row`, a stop of
  // it (or a small piece's loose position): a small piece's cell, the
  // lowest cell a block fills. A piece has no two stops with the same first
  // cell but a small piece's stops in one cell.
  [[nodiscard]] int firstCell(unsigned int piece, int row) const {
    return first_[piece][idx(row)];
  }
  // Relaxed: the arrangement with the pieces at rows[n] as unrank tells it,
  // in place: each small piece at its stop in the pocket of a block's cell,
  // and at its loose position (or only stop) in an empty one. The pieces
  // keep their own places (which copy sits where is not changed).
  void settle(int* rows) const;
  // What the model is, for the log: its cells, pieces and bits.
  [[nodiscard]] std::string describe() const;

 private:
  CellModel() = default;

  // P * c / r, exact where the caller knows it is a whole number no
  // greater than P (a share of a multiset's permutations).
  [[nodiscard]] static std::uint64_t share(std::uint64_t p, std::uint64_t c, std::uint64_t r);
  [[nodiscard]] int pocket(std::size_t small, int place, std::size_t cell) const {
    return pocket_[(small * places_ + idx(place)) * cells_ + cell];
  }

  std::size_t n_ = 0;
  std::size_t cells_ = 0;
  std::vector<Kind> kind_;

  // Every stop of every block (a place): its piece, its position, the cells
  // it fills (bits over the cells) and its number among its piece's stops.
  std::size_t places_ = 0;
  std::vector<unsigned int> placePiece_;
  std::vector<int> placeRow_;
  std::vector<std::uint64_t> placeCells_;
  std::vector<int> placeIndex_;
  // Each block's place at each of its positions (-1 for no stop).
  std::vector<std::vector<int>> placeOf_;
  // The blocks, in the pieces' order.
  std::vector<unsigned int> blocks_;

  // A block of one cell's position in each cell (-1: none), n x cells.
  std::vector<int> blockAt_;
  // The kinds of the permutation: the blocks of one cell, the copies of one
  // as one kind, in the order of their first piece; then the empty cells.
  std::vector<std::vector<unsigned int>> kinds_;
  std::vector<int> kindOf_;
  std::vector<std::uint64_t> kindCount_;
  std::size_t emptyKind_ = 0;
  // The cells the permutation orders, and its count.
  std::size_t free_ = 0;
  std::uint64_t perms_ = 1;

  // The blocks of several cells, and the copies among them (indices into
  // wide_, the first of each group first).
  std::vector<unsigned int> wide_;
  std::vector<int> widePrev_;
  // The joint places: each wide block's place, wide_.size() a joint; the
  // cells a joint fills; and the joint at each mix of places (counted with
  // wideStride_ over the places' numbers among their pieces' stops; -1 for
  // none).
  std::vector<int> jointPlace_;
  std::vector<std::uint64_t> jointCells_;
  std::vector<int> jointOf_;
  std::vector<std::size_t> wideStride_;
  std::uint64_t joints_ = 1;

  // The small pieces, in the pieces' order, and each one's index among
  // them's previous copy (-1 for the first of its copies).
  std::vector<unsigned int> smalls_;
  std::vector<int> smallPrev_;
  // A small piece's cell at each of its positions (-1 for no stop), and
  // its place among its stops in that cell.
  std::vector<std::vector<int>> cellOf_;
  std::vector<std::vector<int>> localOf_;
  // Its stops in each cell, smalls x cells lists (the loose position last).
  std::vector<std::vector<int>> local_;
  // The stop of a small piece in a cell of a block's place: smalls x
  // places x cells, -1 for none.
  std::vector<int> pocket_;
  // The values an empty cell's digit takes (1 + the most stops a small
  // piece has in a cell), and the empty cells.
  std::uint64_t stopBase_ = 1;
  std::size_t empty_ = 0;
  // stopBase_ to the power of empty_: the rank's digits for the stops in the
  // empty cells (relaxedOf); 1 on the relaxed model, whose rank has none.
  std::uint64_t relaxedDiv_ = 1;

  // Each piece's first cell at each of its positions (firstCell; -1 for no
  // stop).
  std::vector<std::vector<int>> first_;

  bool relaxed_ = false;
  std::uint64_t count_ = 0;
  unsigned int bits_ = 0;
  unsigned int relaxedBits_ = 0;
};

// The levels of an end that a full search carried on as the relaxed puzzle's
// takes with it (docs/SLIDE-RELAXED-SWITCH-PLAN.md, C2), counted from its
// newest, level d: the first level made after the switch comes back to
// arrangements of the levels d to d - e - 2 (e the model's empty cells: an
// arrangement's stops are at most e levels apart, and a move is undone in two
// at most), which is e + 3 levels, and `extra` more are taken past them (1:
// the guard, in which nothing may be found).
[[nodiscard]] inline unsigned int wallLevelsFor(const CellModel& model, unsigned int extra) {
  return static_cast<unsigned int>(model.emptyCells()) + 3 + extra;
}

// The corner of the tray's floor (buildTables counts the cells of loose
// stops from it).
[[nodiscard]] std::array<int, 2> floorCorner(const Voxel& tray);

}  // namespace sl::sliding::detail
