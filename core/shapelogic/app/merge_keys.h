// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// The keys a merge of two puzzles compares their parts by (merge.h): a
/// shape's content, a problem's definition as text, and a solution's key.
/// Each is worked out against one puzzle's own parts, with the places of
/// the other puzzle mapped into the first's (MergeMaps), so that a key
/// depends on what a part is and never on where it stands in its list.
/// Then what a solution needs to become one of the other puzzle's: its
/// places moved to that puzzle's hotspots (SolutionRebaser).

#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace sl::app {

/// A 128-bit key: two parts with equal keys are taken as the same (a
/// shape's content, a solution). Ordered, so that a problem's keys are
/// kept as a sorted vector.
struct MergeKey {
  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
  auto operator<=>(const MergeKey&) const = default;
};

/// Makes a MergeKey of the numbers and texts given it, in their order.
class MergeHasher {
 public:
  void u64(std::uint64_t v) {
    hi_ = (hi_ ^ v) * 0x9E3779B97F4A7C15ULL;
    hi_ ^= hi_ >> 32;
    lo_ = (lo_ ^ (v + 0x632BE59BD9B4E019ULL)) * 0xC2B2AE3D27D4EB4FULL;
    lo_ ^= lo_ >> 29;
  }
  void i64(std::int64_t v) { u64(static_cast<std::uint64_t>(v)); }
  /// The bytes and their count (so that two texts one after the other never
  /// read as one).
  void text(std::string_view s);
  [[nodiscard]] MergeKey value() const;

 private:
  std::uint64_t hi_ = 0x243F6A8885A308D3ULL;
  std::uint64_t lo_ = 0x13198A2E03707344ULL;
};

/// "No place": an entry of a PlaceMap whose part the other puzzle lacks.
inline constexpr unsigned int kNoPlace = 0xFFFFFFFF;

/// The places of one list of B (the puzzle merged in) in A (the open one):
/// entry b is the place in A of the part that stands for B's part b, or
/// kNoPlace where A has none. Colors by place too (place 0 is color number
/// 1).
using PlaceMap = std::vector<unsigned int>;

/// Where B's parts stand in A: what every number of B that names a part
/// goes through before it is compared with A's or enters A.
struct MergeMaps {
  PlaceMap shapes;
  PlaceMap colors;
  PlaceMap rodSets;
  /// B's picture ids (PuzzleImage::id) to A's, for the pictures A has.
  std::map<unsigned int, unsigned int> pictures;
};

/// A shape's content: its size and its cells, each cell's state and, unless
/// it is empty, its color: what decides where pieces go. Neither its
/// hotspot nor any attribute. `colors` maps the shape's color places into
/// the other puzzle's (a shape of B: MergeMaps::colors; a color it does not
/// reach or maps to kNoPlace stays apart from every color of A); empty for
/// a shape of A, whose colors stand as they are.
[[nodiscard]] MergeKey shapeContentKey(const Voxel& shape, std::span<const unsigned int> colors = {});

/// The name of a color the other puzzle lacks (DefinitionNames::colors).
inline constexpr std::uint64_t kNoName = ~std::uint64_t{0};

/// What a problem's definition text calls the parts it names, by their
/// places in the problem's puzzle: two parts of two puzzles that stand for
/// the same thing are given the same name, any other part a name of its
/// own. A color only one puzzle has is named kNoName, and the color rules
/// that name it are left out of the text: no cell of a shape both puzzles
/// have is of that color, so such a rule changes nothing of a problem both
/// have (and every problem gets one with each new color). A merge that
/// adds the color brings its rules along (merge_apply.cpp).
struct DefinitionNames {
  std::vector<std::uint64_t> shapes;
  std::vector<std::uint64_t> colors;
  std::vector<std::uint64_t> rodSets;
};

/// A problem's definition as text (io::problemDefinitionText): its pieces
/// with their counts and groups, result, goal, hole limit, color rules,
/// stacks and slide marks, and the XML kept for it; not its name, uid,
/// results, Solver settings or game, and on the sliding grid not its hole
/// limit (a solve sets that from the board and the pieces as it starts, so
/// a copy solved once has one and a copy never solved has none). Every shape, color and rod set is
/// written by its name in `names`, so two problems of two puzzles have the
/// same text exactly when they are the same problem over the same parts.
[[nodiscard]] std::string problemDefinitionText(const Puzzle& puzzle, const Problem& problem,
                                                const DefinitionNames& names);

/// Which solutions of a problem are one and the same: what the solver that
/// found them drops as a copy of another (RotationFilter).
struct SolutionSymmetry {
  /// Solutions the result's own rotations turn into each other are one.
  bool rotations = false;
  /// So are mirror images, the pieces that have a mirror twin among the
  /// pieces changing places with it (only with `rotations`).
  bool mirrors = false;
  bool operator==(const SolutionSymmetry&) const = default;
};

/// What the solver takes for one solution of `problem`, from the problem
/// and its stored Solver settings:
///
/// - a sliding or stacking problem: nothing (the board and its marks are
///   fixed; such a solution is told by its start and its moves);
/// - `keepRotations` stored: nothing (a solve keeps every copy then, mirror
///   images too);
/// - a Tilted Square problem whose pieces are not turned over (`flipPieces`
///   stored off): nothing (the pieces are placed with limits on their
///   orientations, and a solve with limits drops no copy);
/// - else the result's rotations; and its mirror images where the result
///   mirrors onto itself, every piece is its own mirror image or has a twin
///   among the pieces (mirrorPairs, as the assemblers ask it) and
///   `keepMirrors` is not stored.
///
/// A solve told to compare completely (`deepSymmetry`: every rotation of
/// the grid and every shift, not only the result's own) drops more than
/// this says; the key does not follow it, so it never takes two solutions
/// such a solve kept for one.
[[nodiscard]] SolutionSymmetry solutionSymmetry(const Puzzle& puzzle, const Problem& problem);

/// What both of two solves take for one solution: no more than either
/// does, so that none that either solve kept apart are joined.
[[nodiscard]] constexpr SolutionSymmetry commonSymmetry(SolutionSymmetry a, SolutionSymmetry b) {
  const bool rotations = a.rotations && b.rotations;
  return SolutionSymmetry{rotations, rotations && a.mirrors && b.mirrors};
}

/// One placed piece of an assembly turned: its part and its form (the
/// cells it fills and how it looks there, as SolutionKeyer tells a piece).
struct PieceForm {
  /// The piece's place in the turned assembly, in the problem's piece
  /// order: the piece's own number as it is and under a rotation. A mirror
  /// image has the placed pieces of each part before its others, and the
  /// pieces of a twin pair in each other's places.
  unsigned int piece = 0;
  /// The part of the problem the piece is of.
  unsigned int part = 0;
  MergeKey form;
};

/// The pieces of an assembly under one turn: the placed ones in piece
/// order, and how many pieces of each part are not placed.
struct TurnedPieces {
  std::vector<PieceForm> placed;
  std::vector<unsigned int> unplaced;
};

/// A solution's pieces under each turn a SolutionKeyer takes it by
/// (SolutionKeyer::turns, the solution as it is first); none where the
/// turn gives no solution of the problem.
using PieceForms = std::vector<std::optional<TurnedPieces>>;

/// One turn a SolutionKeyer takes a solution by.
struct SolutionTurn {
  /// The grid's transformation that turns the whole assembly so (0: as it
  /// is); kTransformUndefined where the grid names none for a mirror
  /// followed by a rotation.
  unsigned char transformation = 0;
  /// The turn is a mirror image.
  bool mirror = false;
  bool operator==(const SolutionTurn&) const = default;
};

/// The keys of the solutions of one problem: two solutions of problems
/// with equal definitions are the same solution when their keys are equal.
/// A key is worked out against the puzzle's own shapes, so it depends
/// neither on places in a list nor on the shapes' hotspots (which a solve
/// moves).
///
/// An assembly puzzle's solution is told by its **cell form**: for each
/// piece, in the problem's piece order, where its shape turned by its
/// placement lies (the cells it fills, as Assembly::createSpace puts them)
/// and how it looks there (the smallest transformation with that look, so
/// that a piece with cells of several colors turned onto the same cells is
/// told apart, as the solver tells it); the pieces of one part are
/// interchangeable, so the forms of its placed pieces are sorted, and of
/// the others only their number counts. The key is the smallest of that
/// form over the solution turned by each transformation of `symmetry`
/// (Assembly::transform, the solver's own; a mirror image that needs a
/// mirrored piece or the wrong number of pieces of a shape is no solution
/// and is left out, as Assembly::smallerUnder leaves it out). The
/// take-apart plays no part: the same assembly with and without one is the
/// same solution.
///
/// A sliding or stacking solution is told by its start layout and its
/// moves: the form of each piece at the start, then the take-apart tree
/// walked in order (each node's pieces and each state's places and
/// orientations, a rotation's pivot); the pieces of one part numbered by
/// where they start, so that two of one shape changing names change
/// nothing. The same start with another path is another solution. A
/// stacking disc is placed by its center, wherever its shape's hotspot is
/// (stacking::ensureHotspot).
///
/// A solution whose placements are not the problem's (another number of
/// them, or an orientation a piece cannot take: a damaged file's) is told
/// by its numbers as they are, and turned by nothing.
///
/// The puzzle and the problem must outlive the keyer and stay as they are.
class SolutionKeyer {
 public:
  /// `symmetry`: what to take for one solution (solutionSymmetry, or
  /// commonSymmetry of two problems' lists); no more of it is applied than
  /// the problem has (symmetry()).
  SolutionKeyer(const Puzzle& puzzle, const Problem& problem, SolutionSymmetry symmetry);
  ~SolutionKeyer();
  SolutionKeyer(const SolutionKeyer&) = delete;
  SolutionKeyer& operator=(const SolutionKeyer&) = delete;

  /// The key of a solution of the problem (one of its saved ones or not).
  [[nodiscard]] MergeKey key(const Solution& solution);

  /// The solution's key under each symmetry at once: as it is, under the
  /// result's rotations, and under its mirrors too. A level past symmetry()
  /// holds the one before it, so the last is key().
  [[nodiscard]] std::array<MergeKey, 3> keys(const Solution& solution);

  /// Whether the solution still fits the problem's pieces: one placement
  /// for each piece, each part with at least its fewest pieces placed,
  /// every piece on cells of the result, no two on one cell, and (but on a
  /// sliding board) every cell the result must have filled covered. A
  /// stacking solution: one placement for each disc. A solution that does
  /// not is a stale one: the problem's pieces were changed after it was
  /// found.
  [[nodiscard]] bool fits(const Solution& solution);

  /// The symmetry applied: `symmetry` as far as the problem has it.
  [[nodiscard]] SolutionSymmetry symmetry() const;

  /// The turns of symmetry(), the ones key() takes its smallest form over:
  /// none first, then the result's other rotations, then (with mirrors)
  /// one mirror of the result's and that mirror followed by each rotation.
  [[nodiscard]] std::vector<SolutionTurn> turns() const;

  /// The pieces of an assembly solution under each of turns(): the forms
  /// key() is made of, piece by piece, so that two solutions can be
  /// compared by the pieces that lie alike (solution_swaps.h). A turn that
  /// gives no solution has none, as key() leaves it out (a mirror image
  /// that needs a mirrored piece or the wrong number of pieces of a shape).
  /// Every turn has none for a solution whose placements are not the
  /// problem's (another number of them, or an orientation a piece cannot
  /// take). Of a sliding or stacking solution: the start layout, as it is.
  [[nodiscard]] PieceForms pieceForms(const Solution& solution);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

/// The keys of a problem's saved solutions, under each symmetry its solve
/// may have taken them by, and what the list itself says of that solve.
struct SavedSolutionKeys {
  /// The keys in the list's order: [0] of the solutions as they are, [1]
  /// under the result's rotations, [2] under its mirrors too
  /// (SolutionKeyer::keys).
  std::array<std::vector<MergeKey>, 3> keys;
  /// What the problem and its stored Solver settings say its solve takes
  /// for one solution: solutionSymmetry(), as far as the problem has it
  /// (SolutionKeyer::symmetry). A level of `keys` past it holds the one
  /// before it.
  SolutionSymmetry stored;
  /// The symmetry the list alone bears out: `stored`, less what would take
  /// two of its saved solutions for one though they differ. A solve keeps
  /// one solution of each kind it tells apart, so a list that holds a
  /// solution and its mirror image was made with mirror images kept,
  /// whatever the stored settings say (a file the original wrote and one
  /// the command line solved store none; a setting may be changed after
  /// the solve). Two lists are read together: commonSymmetry.
  SolutionSymmetry symmetry;
  /// The saved solutions that no longer fit their pieces
  /// (SolutionKeyer::fits).
  std::uint64_t stale = 0;

  /// The keys under `s`.
  [[nodiscard]] const std::vector<MergeKey>& under(SolutionSymmetry s) const {
    return keys[s.mirrors ? 2 : s.rotations ? 1 : 0];
  }
};

/// The keys of the saved solutions of a problem (SavedSolutionKeys). Two
/// problems' solutions are compared under commonSymmetry of the two.
[[nodiscard]] SavedSolutionKeys savedSolutionKeys(const Puzzle& puzzle, const Problem& problem);

/// The symmetry the saved solutions of two problems with the same
/// definition are compared under: what both problems' settings say
/// (`stored`), less what would take any two solutions of the two lists
/// together for one though they differ, whichever list each is in. So a
/// merge joins no two solutions that either solve kept apart, even when
/// neither list alone shows that it did: a solution in one file and its
/// mirror image in the other are two solutions (solved with mirror images
/// kept and no setting stored, then each list thinned or its solve paused
/// elsewhere), and so are two rotated copies.
///
/// The price would be a solution kept twice, where two solves that both
/// drop such copies kept another copy each. A solve of this program does
/// not: of the copies of a solution it keeps the smallest by an order the
/// problem alone gives (Assembly::compare, the hotspots where every solve
/// puts them), so with copies dropped it keeps the very copy a solve with
/// them kept holds too.
[[nodiscard]] SolutionSymmetry commonSymmetry(const SavedSolutionKeys& a,
                                              const SavedSolutionKeys& b);

/// The key of each saved solution of a problem, in the list's order, under
/// `symmetry` (SolutionKeyer).
[[nodiscard]] std::vector<MergeKey> solutionKeys(const Puzzle& puzzle, const Problem& problem,
                                                 SolutionSymmetry symmetry);

/// The same under the symmetry the problem's own list bears out
/// (savedSolutionKeys).
[[nodiscard]] std::vector<MergeKey> solutionKeys(const Puzzle& puzzle, const Problem& problem);

/// Solutions of one problem made solutions of the same problem in another
/// puzzle whose shapes' hotspots differ. A placement is where a piece's
/// hotspot goes, and so is each place of a take-apart's or a path's states;
/// a solve moves the hotspots (prepareShapesForSolving), so a shape solved
/// in one copy of a file and never in the other can differ in its hotspot
/// alone. Each place is moved by the difference of the two hotspots under
/// the piece's orientation there, which leaves every piece on the cells it
/// was on.
///
/// The two problems must have the same parts in the same order with the
/// same most pieces, each part's shapes with the same cells (problems with
/// equal definitions; or a problem and its copy over another puzzle's
/// shapes). Both puzzles and problems must outlive the rebaser and stay as
/// they are.
class SolutionRebaser {
 public:
  SolutionRebaser(const Puzzle& from, const Problem& fromProblem, const Puzzle& to,
                  const Problem& toProblem);
  ~SolutionRebaser();
  SolutionRebaser(const SolutionRebaser&) = delete;
  SolutionRebaser& operator=(const SolutionRebaser&) = delete;

  /// False when every part's shape has the same hotspot in both puzzles: a
  /// solution then stands in the other puzzle as it is.
  [[nodiscard]] bool needed() const;

  /// The solution for the other puzzle: its placements and its states'
  /// places moved, all else as it was (its numbers, its id, its kept XML).
  /// None when it cannot be told to fill the same cells there: the
  /// problems' pieces differ in number, or a piece's shape turned as the
  /// solution has it is not the same in both puzzles (it is then not a
  /// solution of the other problem, and is not merged).
  [[nodiscard]] std::optional<Solution> rebased(const Solution& solution);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace sl::app
