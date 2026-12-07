// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// Trying a Tilted Square problem's pieces at the other tilts of its tray
/// (decision 0056, stage H of docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md):
/// for each tilt in turn, every board the tray gives at that slope
/// (tilted::placements()), the problem solved on each by an ordinary solve
/// on a puzzle of the job's own, and the boards' assemblies made one list:
/// an arrangement of the pieces that fits on several boards is one assembly
/// of the tilt (AssemblyForms). On a thread of its own, with progress and a
/// stop. New code; the pattern is PlacementFit.

#include "shapelogic/app/background_job.h"
#include "shapelogic/model/tilt_result.h"
#include "shapelogic/model/tilted_tray.h"
#include "shapelogic/solve/solve_session.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sl {
class Problem;
class Puzzle;
}  // namespace sl

namespace sl::app {

/// The tilts tried beside `tray`'s own: kOtherTilts without the tray's
/// slope (all seven for a tray at a tilt that is none of them).
[[nodiscard]] std::vector<TiltSlope> otherTiltsOf(const tilted::Tray& tray);

/// What bounds a try of the other tilts.
struct TiltLimits {
  /// The most assemblies of one tilt compared with one another, in the order
  /// found: past it the tilt ends there, its count that of the ones
  /// compared, said to be "at least" (TiltResult::atLeast).
  std::size_t maxCompared = 100'000;
};

/// The form of an assembly of a one-layer problem that every assembly with
/// the same arrangement of the pieces shares: the pieces' cells moved so
/// that the least x and the least y are 0, the least of the four quarter
/// turns in the plane, or with `mirrored` of those and their mirror images
/// (the pieces may be turned over). Two assemblies have the same form when
/// one is the other moved by whole cells, turned by quarter turns (and
/// mirrored), whichever board each was found on; pieces of one part may
/// change places. A cell counts with its state and color.
class AssemblyForms {
 public:
  /// The forms of `problem`'s assemblies; both must outlive it, and the
  /// pieces' shapes must not change meanwhile.
  AssemblyForms(const Puzzle& puzzle, const Problem& problem, bool mirrored);

  /// The form of `assembly` (its placements as the problem's pieces): a
  /// string to compare and to hash, nothing to read.
  [[nodiscard]] std::string form(const Assembly& assembly);

 private:
  struct PieceCell {
    int x;
    int y;
    int value;
  };
  /// The cells of part `part` turned by `transformation`, from its hotspot.
  const std::vector<PieceCell>& cellsOf(unsigned int part, unsigned char transformation);

  const Puzzle& puzzle_;
  const Problem& problem_;
  bool mirrored_;
  std::map<std::pair<unsigned int, unsigned char>, std::vector<PieceCell>> cells_;
};

/// Where a tilt of a try stands.
enum class TiltState : std::uint8_t {
  Waiting,   ///< not begun
  Running,   ///< under way
  Finished,  ///< tried to the end (TiltResult::finished)
  Stopped,   ///< begun and not finished: the try was stopped or failed on it
};

/// One tilt of a try: TiltResult's counts without its assemblies.
struct TiltProgress {
  TiltSlope slope;
  TiltState state = TiltState::Waiting;
  unsigned int boards = 0;
  unsigned int tried = 0;
  std::uint64_t assemblies = 0;
  bool atLeast = false;
  bool operator==(const TiltProgress&) const = default;
};

/// Where a try of the other tilts stands.
struct TiltFitProgress {
  bool active = false;
  /// The tilts in the order tried.
  std::vector<TiltProgress> tilts;
  /// The tilts finished.
  unsigned int done = 0;
  /// How far the solve of the board under way is, 0 .. 1.
  float current = 0;
  /// Ended before every tilt was finished (stopped, or by an error).
  bool stopped = false;
  /// What ended it early, when it was no stop: a solve that could not start
  /// or an internal error.
  std::optional<std::string> failure;
};

/// One try: the tilts in turn, on a thread of its own. It works on
/// `scratch`, a puzzle of its own, so nothing it does touches the document;
/// the document takes each tilt's result as it ends (takeResults()).
class TiltFit final : public BackgroundJob {
 public:
  /// Starts at once. `scratch` is a tilted puzzle whose shape 0 is the board
  /// and whose problem 0 is the problem to try, its result the board; its
  /// tray gives everything but the slope and the shift, which the job sets
  /// tilt by tilt (`tilts`, each one of kOtherTilts). `options` are the
  /// solve's: the pieces turned over or not, the threads, and how many
  /// assemblies are kept to show (solutionLimit, solutionDrop, as a solve
  /// that saves its assemblies keeps them); nothing is taken apart.
  TiltFit(std::unique_ptr<Puzzle> scratch, const std::vector<TiltSlope>& tilts,
          SolveOptions options, const TiltLimits& limits = {});
  /// Stops and waits.
  ~TiltFit() override;

  /// The kind of every TiltFit: the document's key for it.
  static constexpr Kind kKind = Kind::TiltFit;
  /// Any thread.
  [[nodiscard]] TiltFitProgress progress() const;
  /// The results of the tilts that ended since the last call, in the order
  /// tried: each tilt finished, and the one a stop or a failure ended, with
  /// what it had found (a tilt whose boards were not yet listed has none).
  /// Any thread.
  [[nodiscard]] std::vector<TiltResult> takeResults();

 private:
  void run() override;
  /// Pauses the solve of the board under way.
  void onStop() override;
  /// Tries tilt `index`; false when the job is to end.
  bool tryTilt(std::size_t index);
  /// How a board's solve ended.
  struct BoardEnd {
    SolveState state = SolveState::Idle;
    std::optional<std::string> failure;
  };
  /// Solves the problem on the board `tray` gives at `at`, its assemblies
  /// kept in the scratch problem; pauses it past `budget` assemblies.
  BoardEnd solveBoard(tilted::Tray tray, const tilted::Placed& at, std::uint64_t budget);

  std::unique_ptr<Puzzle> puzzle_;
  /// The scratch's tray as it was given: every tilt starts from it.
  tilted::Tray base_;
  /// A board's solve: every assembly kept, none taken apart.
  SolveOptions options_;
  /// How the assemblies to show are kept: the caller's limit and drop.
  unsigned int keepLimit_;
  unsigned int keepDrop_;
  TiltLimits limits_;
  AssemblyForms forms_;

  /// Under mutex_: the tilts' counts, the results not yet taken and the
  /// solve under way (null between boards).
  std::vector<TiltProgress> tilts_;
  std::vector<TiltResult> results_;
  SolveSession* session_ = nullptr;
};

}  // namespace sl::app
