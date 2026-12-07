// SPDX-License-Identifier: GPL-3.0-or-later
// New code (decision 0056, stage H of
// docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md).
#include "shapelogic/app/tilt_fit.h"

#include "shapelogic/app/tray_board.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>
#include <unordered_set>

namespace sl::app {

std::vector<TiltSlope> otherTiltsOf(const tilted::Tray& tray) {
  std::vector<TiltSlope> out;
  for (const TiltSlope slope : kOtherTilts) {
    if (slope.down != tray.down || slope.over != tray.over) {
      out.push_back(slope);
    }
  }
  return out;
}

// ---- the form of an assembly ------------------------------------------------------

AssemblyForms::AssemblyForms(const Puzzle& puzzle, const Problem& problem, bool mirrored)
    : puzzle_(puzzle), problem_(problem), mirrored_(mirrored) {}

const std::vector<AssemblyForms::PieceCell>& AssemblyForms::cellsOf(unsigned int part,
                                                                   unsigned char transformation) {
  const auto found = cells_.find({part, transformation});
  if (found != cells_.end()) {
    return found->second;
  }
  std::vector<PieceCell> cells;
  const std::unique_ptr<Voxel> turned = problem_.partShape(puzzle_, part).clone();
  const bool possible = turned->transform(transformation);
  SL_ASSERT_MSG(possible, "an assembly places a piece in a turn its grid does not have");
  for (unsigned int y = 0; y < turned->getY(); y++) {
    for (unsigned int x = 0; x < turned->getX(); x++) {
      // one layer: a piece lying in the plane has its cells in one
      for (unsigned int z = 0; z < turned->getZ(); z++) {
        if (!turned->isEmpty(x, y, z)) {
          cells.push_back({static_cast<int>(x) - turned->getHx(),
                           static_cast<int>(y) - turned->getHy(),
                           static_cast<int>(turned->get(x, y, z))});
        }
      }
    }
  }
  return cells_.emplace(std::pair{part, transformation}, std::move(cells)).first->second;
}

std::string AssemblyForms::form(const Assembly& assembly) {
  // each placed piece: its part and its cells where the assembly puts them
  struct Piece {
    unsigned int part;
    std::vector<PieceCell> cells;
  };
  std::vector<Piece> pieces;
  for (unsigned int i = 0; i < assembly.placementCount(); i++) {
    if (!assembly.isPlaced(i)) {
      continue;
    }
    const unsigned int part = problem_.getPartIdToPieceId(i);
    Piece piece{part, cellsOf(part, assembly.getTransformation(i))};
    for (PieceCell& c : piece.cells) {
      c.x += assembly.getX(i);
      c.y += assembly.getY(i);
    }
    pieces.push_back(std::move(piece));
  }

  const auto cellLess = [](const PieceCell& a, const PieceCell& b) {
    return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.value < b.value;
  };
  std::string best;
  bool any = false;
  std::vector<Piece> turned;
  std::string text;
  // the four quarter turns, and with `mirrored` each of them mirrored
  for (unsigned int turn = 0; turn < (mirrored_ ? 8U : 4U); turn++) {
    turned = pieces;
    int minX = std::numeric_limits<int>::max();
    int minY = std::numeric_limits<int>::max();
    for (Piece& piece : turned) {
      for (PieceCell& c : piece.cells) {
        int x = turn >= 4 ? -c.x : c.x;
        int y = c.y;
        for (unsigned int quarter = 0; quarter < turn % 4; quarter++) {
          const int was = x;
          x = -y;
          y = was;
        }
        c.x = x;
        c.y = y;
        minX = std::min(minX, x);
        minY = std::min(minY, y);
      }
    }
    for (Piece& piece : turned) {
      for (PieceCell& c : piece.cells) {
        c.x -= minX;
        c.y -= minY;
      }
      std::sort(piece.cells.begin(), piece.cells.end(), cellLess);
    }
    // pieces of one part may change places: the pieces in a fixed order
    std::sort(turned.begin(), turned.end(), [&](const Piece& a, const Piece& b) {
      if (a.part != b.part) {
        return a.part < b.part;
      }
      return std::lexicographical_compare(a.cells.begin(), a.cells.end(), b.cells.begin(),
                                          b.cells.end(), cellLess);
    });
    // written out: every number in two bytes (a tray is at most 64 cells a
    // side, a part's number at most 65535)
    text.clear();
    const auto put = [&text](unsigned int v) {
      text.push_back(static_cast<char>(v & 0xFFU));
      text.push_back(static_cast<char>((v >> 8) & 0xFFU));
    };
    for (const Piece& piece : turned) {
      put(piece.part);
      put(static_cast<unsigned int>(piece.cells.size()));
      for (const PieceCell& c : piece.cells) {
        put(static_cast<unsigned int>(c.x));
        put(static_cast<unsigned int>(c.y));
        put(static_cast<unsigned int>(c.value));
      }
    }
    if (!any || text < best) {
      best = text;
      any = true;
    }
  }
  return best;
}

// ---- the job ------------------------------------------------------------------------

namespace {

/// The assemblies of a tilt kept to show, as a solve that saves its
/// assemblies keeps them (SolveSession's SaveAssemblies and
/// trimSavedSolutions): every `drop`-th in the order found, and past
/// `limit` one of those kept goes, so that they stay spread evenly over all
/// found; when a whole round has gone, every other one is kept from then on.
class KeptEvenly {
 public:
  KeptEvenly(unsigned int limit, unsigned int drop) : limit_(limit), drop_(std::max(drop, 1U)) {}

  /// The tilt's assembly number `number` (from 0, in the order found).
  void found(std::uint64_t number, const Assembly& assembly, const tilted::Placed& board) {
    const std::uint64_t drop = drop_ * multiplicator_;
    if (number % drop == 0) {
      kept_.push_back(TiltAssembly{assembly, number, board.shiftX, board.shiftY});
    }
    if (limit_ == 0 || kept_.size() <= limit_) {
      return;
    }
    const std::uint64_t idx = (number % (limit_ * drop)) / drop;
    if (idx == limit_ - 1) {
      multiplicator_ *= 2;
    }
    kept_.erase(kept_.begin() + static_cast<std::ptrdiff_t>(idx + 1));
  }

  [[nodiscard]] const std::vector<TiltAssembly>& kept() const { return kept_; }

 private:
  std::uint64_t limit_;
  std::uint64_t drop_;
  std::uint64_t multiplicator_ = 1;
  std::vector<TiltAssembly> kept_;
};

}  // namespace

TiltFit::TiltFit(std::unique_ptr<Puzzle> scratch, const std::vector<TiltSlope>& tilts,
                 SolveOptions options, const TiltLimits& limits)
    : puzzle_(std::move(scratch)),
      // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a tilted puzzle, asserted below
      base_(*puzzle_->tray()),
      options_(std::move(options)),
      keepLimit_(options_.solutionLimit),
      keepDrop_(options_.solutionDrop),
      limits_(limits),
      forms_(*puzzle_, puzzle_->getProblem(0), options_.flipPieces) {
  SL_ASSERT(puzzle_->tray().has_value() && puzzle_->getNumberOfShapes() >= 1 &&
            puzzle_->getNumberOfProblems() == 1);
  // every assembly of a board kept, in the order found; nothing taken apart
  options_.justCount = false;
  options_.disassemble = false;
  options_.keepAssemblies = false;
  options_.order = SolutionOrder::Unsorted;
  options_.solutionLimit = 0;
  options_.solutionDrop = 1;
  tilts_.reserve(tilts.size());
  for (const TiltSlope slope : tilts) {
    SL_ASSERT(isOtherTilt(slope));
    tilts_.push_back(TiltProgress{slope, TiltState::Waiting, 0, 0, 0, false});
  }
  start();
}

TiltFit::~TiltFit() { finish(); }

void TiltFit::onStop() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (session_ != nullptr) {
    session_->pause();
  }
}

TiltFit::BoardEnd TiltFit::solveBoard(tilted::Tray tray, const tilted::Placed& at,
                                      std::uint64_t budget) {
  setScratchBoard(*puzzle_, std::move(tray), at);
  SolveSession session(*puzzle_, puzzle_->getProblem(0), options_);
  // the solve is seen by stop() and progress() while it is here
  struct Shown {
    TiltFit& fit;
    Shown(TiltFit& f, SolveSession& s) : fit(f) {
      const std::lock_guard<std::mutex> lock(fit.mutex_);
      fit.session_ = &s;
    }
    ~Shown() {
      const std::lock_guard<std::mutex> lock(fit.mutex_);
      fit.session_ = nullptr;
    }
    Shown(const Shown&) = delete;
    Shown& operator=(const Shown&) = delete;
  };
  BoardEnd end;
  const Shown shown(*this, session);
  if (const Result<void> started = session.start(); !started) {
    end.failure = started.error().message;
    return end;
  }
  // a stop asked for before the solve began found nothing to pause
  if (stop_.stopRequested()) {
    session.pause();
  }
  // Waiting, with an eye on the count: past the budget the rest of the
  // board is not compared, so the solve need not find it. A short board is
  // over within the first naps; a long one is looked at 100 times a second.
  std::chrono::microseconds nap(100);
  while (isActive(session.state())) {
    if (session.progress().assemblies > budget) {
      session.pause();
      break;
    }
    std::this_thread::sleep_for(nap);
    nap = std::min(nap * 2, std::chrono::microseconds(10'000));
  }
  session.wait();
  end.state = session.state();
  if (end.state == SolveState::Error) {
    const std::optional<SolveFailure> why = session.failure();
    if (why && boardTakesNone(*why)) {
      // (the solve dropped what its problem held as it began: no assembly)
      end.state = SolveState::Finished;
    } else {
      end.failure = why ? why->message : std::string("the solve failed");
    }
  }
  return end;
}

bool TiltFit::tryTilt(std::size_t index) {
  TiltResult result;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    result.slope = tilts_[index].slope;
    tilts_[index].state = TiltState::Running;
  }
  tilted::Tray tray = base_;
  tray.down = result.slope.down;
  tray.over = result.slope.over;
  tray.placement = tilted::Tray::Placement::Best;

  // every board the tray gives at this tilt
  const tilted::Placements boards = tilted::placements(tray, stop_.token());
  if (stop_.stopRequested()) {
    // cut short: the boards are not known, and nothing was tried
    const std::lock_guard<std::mutex> lock(mutex_);
    tilts_[index].state = TiltState::Waiting;
    return false;
  }
  result.boards = static_cast<unsigned int>(boards.boards.size());
  result.atLeast = !boards.complete;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    tilts_[index].boards = result.boards;
    tilts_[index].atLeast = result.atLeast;
  }

  // The boards' assemblies as one list: each arrangement once, the first
  // board it was found on its board.
  std::unordered_set<std::string> seen;
  KeptEvenly kept(keepLimit_, keepDrop_);
  std::uint64_t compared = 0;
  bool full = false;
  std::optional<std::string> failure;
  for (const tilted::Placed& board : boards.boards) {
    if (stop_.stopRequested()) {
      break;
    }
    const std::uint64_t budget = limits_.maxCompared - compared;
    const BoardEnd end = solveBoard(tray, board, budget);
    if (end.failure) {
      failure = end.failure;
      break;
    }
    // what the solve found on this board, in the order found (a board
    // that takes no pieces holds none); of a board the stop cut short,
    // what it had found, which are assemblies all the same
    const Problem& problem = puzzle_->getProblem(0);
    const std::uint64_t found = problem.getNumberOfSavedSolutions();
    for (unsigned int i = 0; i < found && compared < limits_.maxCompared; i++) {
      const Assembly& assembly = problem.getSavedSolution(i).getAssembly();
      compared++;
      if (seen.insert(forms_.form(assembly)).second) {
        kept.found(result.assemblies, assembly, board);
        result.assemblies++;
      }
    }
    if (found > budget) {
      // the limit: the rest of this board and the boards after it are not
      // compared
      full = true;
    } else if (end.state == SolveState::Finished) {
      result.tried++;
    }
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      tilts_[index].tried = result.tried;
      tilts_[index].assemblies = result.assemblies;
    }
    if (full || end.state != SolveState::Finished) {
      break;
    }
  }
  result.finished = !failure && (full || result.tried == result.boards);
  result.atLeast = result.atLeast || full;
  result.kept = kept.kept();

  const std::lock_guard<std::mutex> lock(mutex_);
  tilts_[index].state = result.finished ? TiltState::Finished : TiltState::Stopped;
  tilts_[index].atLeast = result.atLeast;
  const bool finished = result.finished;
  results_.push_back(std::move(result));
  if (failure) {
    failure_ = std::move(failure);
  }
  return finished;
}

void TiltFit::run() {
  // the list's length is fixed once the job is made
  for (std::size_t k = 0; k < tilts_.size(); k++) {
    if (stop_.stopRequested() || !tryTilt(k)) {
      break;
    }
    countDone();
  }
}

TiltFitProgress TiltFit::progress() const {
  TiltFitProgress p;
  p.active = active();
  p.done = done();
  const std::lock_guard<std::mutex> lock(mutex_);
  p.tilts = tilts_;
  p.failure = failure_;
  p.stopped = !p.active && p.done < tilts_.size();
  if (session_ != nullptr) {
    p.current = session_->progress().assemblyFraction;
  }
  return p;
}

std::vector<TiltResult> TiltFit::takeResults() {
  const std::lock_guard<std::mutex> lock(mutex_);
  std::vector<TiltResult> out;
  out.swap(results_);
  return out;
}

}  // namespace sl::app
