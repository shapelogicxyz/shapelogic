// SPDX-License-Identifier: GPL-3.0-or-later
// New code (decision 0045, stage B of docs/TILTED-SQUARE-PLAN.md): what a
// document does with a tilted tray. The geometry is model/tilted_tray.h.
// The other tilts (decision 0056) are at the end.

#include "shapelogic/app/document.h"
#include "shapelogic/app/document_internal.h"
#include "shapelogic/app/tray_board.h"
#include "shapelogic/app/tray_edits.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/tilted_tray.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sl::app {

namespace {

/// The tray with the shift it will use: the best one, or the custom one in
/// its canonical form.
tilted::Tray resolved(tilted::Tray tray) {
  if (tray.placement == tilted::Tray::Placement::Best) {
    const tilted::Placed best = tilted::bestShift(tray);
    tray.shiftX = best.shiftX;
    tray.shiftY = best.shiftY;
  } else {
    const tilted::Point at = tilted::canonicalShift(tray, {tray.shiftX, tray.shiftY});
    tray.shiftX = at.x;
    tray.shiftY = at.y;
  }
  return tray;
}

/// A point of a layout's box in the tray's own frame, and back.
tilted::Point boxToTray(const tilted::Tray& tray, const tilted::Layout& lay, tilted::Point b) {
  return tilted::Turn(tray).toTray({b.x - lay.corners[0].x, b.y - lay.corners[0].y});
}
tilted::Point trayToBox(const tilted::Tray& tray, const tilted::Layout& lay, tilted::Point p) {
  const tilted::Point g = tilted::Turn(tray).toGrid(p);
  return {g.x + lay.corners[0].x, g.y + lay.corners[0].y};
}

/// The tray of a puzzle that has one.
const tilted::Tray& trayOf(const Puzzle& puzzle) {
  const std::optional<tilted::Tray>& tray = puzzle.tray();
  SL_ASSERT(tray.has_value());
  // NOLINTNEXTLINE(bugprone-unchecked-optional-access): asserted on the line above
  return *tray;
}

/// True when shape `v` is the board `lay` gives.
bool isBoardOf(const Voxel& v, const tilted::Layout& lay) {
  if (v.getX() != lay.sizeX || v.getY() != lay.sizeY || v.getZ() != 1) {
    return false;
  }
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    const VoxelType want =
        lay.cells[i] == tilted::Cell::Whole ? Voxel::kVariable : Voxel::kEmpty;
    if (v.get(i) != want) {
      return false;
    }
  }
  return true;
}

}  // namespace

void fillTrayBoard(Voxel& board, const tilted::Layout& lay) {
  board.resize(lay.sizeX, lay.sizeY, 1, Voxel::kEmpty);
  {
    const Voxel::BatchEdit batch(board);
    for (unsigned int i = 0; i < board.getXYZ(); i++) {
      board.set(i, lay.cells[i] == tilted::Cell::Whole ? Voxel::kVariable : Voxel::kEmpty);
    }
  }
  board.setHotspot(0, 0, 0);
}

bool onTray(const Voxel& v, const tilted::Layout& lay) {
  if (v.getX() != lay.sizeX || v.getY() != lay.sizeY || v.getZ() != 1) {
    return false;
  }
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    if (!v.isEmpty(i) && lay.cells[i] != tilted::Cell::Whole) {
      return false;
    }
  }
  return true;
}

unsigned int keepOnTray(Voxel& v, const Voxel& before, const tilted::Layout& lay) {
  SL_ASSERT(v.getXYZ() == before.getXYZ() && v.getXYZ() == lay.cells.size());
  unsigned int changed = 0;
  const Voxel::BatchEdit batch(v);
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    if (lay.cells[i] != tilted::Cell::Whole) {
      // off the board an edit changes nothing: what was there stays
      v.set(i, before.get(i));
    }
    changed += v.get(i) != before.get(i) ? 1 : 0;
  }
  return changed;
}

std::optional<tilted::Point> cellsMiddle(const Voxel& v) {
  double sx = 0.0;
  double sy = 0.0;
  unsigned int n = 0;
  for (unsigned int y = 0; y < v.getY(); y++) {
    for (unsigned int x = 0; x < v.getX(); x++) {
      if (!v.isEmpty(x, y, 0)) {
        sx += static_cast<double>(x) + 0.5;
        sy += static_cast<double>(y) + 0.5;
        n++;
      }
    }
  }
  if (n == 0) {
    return std::nullopt;
  }
  return tilted::Point{sx / n, sy / n};
}

std::optional<TrayFit> fitToTray(const Voxel& piece, std::optional<tilted::Point> want,
                                 const tilted::Layout& lay) {
  struct At {
    unsigned int x;
    unsigned int y;
    VoxelType value;
  };
  std::vector<At> cells;
  unsigned int x0 = piece.getX();
  unsigned int y0 = piece.getY();
  unsigned int x1 = 0;
  unsigned int y1 = 0;
  for (unsigned int z = 0; z < piece.getZ(); z++) {
    for (unsigned int y = 0; y < piece.getY(); y++) {
      for (unsigned int x = 0; x < piece.getX(); x++) {
        if (piece.isEmpty(x, y, z)) {
          continue;
        }
        if (z > 0) {
          return std::nullopt;  // it does not lie flat
        }
        cells.push_back({x, y, piece.get(x, y, z)});
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x);
        y1 = std::max(y1, y);
      }
    }
  }
  TrayFit out;
  out.shape = piece.clone();
  out.shape->resize(lay.sizeX, lay.sizeY, 1, Voxel::kEmpty);
  out.shape->setAll(Voxel::kEmpty);
  out.shape->setHotspot(0, 0, 0);
  out.fits = true;
  if (cells.empty()) {
    return out;
  }
  const unsigned int w = x1 - x0 + 1;
  const unsigned int h = y1 - y0 + 1;
  if (w > lay.sizeX || h > lay.sizeY) {
    return std::nullopt;
  }
  // the middle of the cells, from the low corner of their box
  double mx = 0.0;
  double my = 0.0;
  for (const At& c : cells) {
    mx += static_cast<double>(c.x - x0) + 0.5;
    my += static_cast<double>(c.y - y0) + 0.5;
  }
  mx /= static_cast<double>(cells.size());
  my /= static_cast<double>(cells.size());
  const tilted::Point to = want ? *want
                                : tilted::Point{static_cast<double>(lay.sizeX) / 2.0,
                                                static_cast<double>(lay.sizeY) / 2.0};

  // the place nearest `to` where every cell is whole; with none, the
  // nearest place
  bool bestWhole = false;
  double bestDist = std::numeric_limits<double>::infinity();
  unsigned int bestX = 0;
  unsigned int bestY = 0;
  for (unsigned int oy = 0; oy + h <= lay.sizeY; oy++) {
    for (unsigned int ox = 0; ox + w <= lay.sizeX; ox++) {
      const bool whole = std::all_of(cells.begin(), cells.end(), [&](const At& c) {
        return lay.at(ox + c.x - x0, oy + c.y - y0) == tilted::Cell::Whole;
      });
      const double dx = static_cast<double>(ox) + mx - to.x;
      const double dy = static_cast<double>(oy) + my - to.y;
      const double dist = (dx * dx) + (dy * dy);
      if ((whole && !bestWhole) || (whole == bestWhole && dist < bestDist - 1e-9)) {
        bestWhole = whole;
        bestDist = dist;
        bestX = ox;
        bestY = oy;
      }
    }
  }
  {
    const Voxel::BatchEdit batch(*out.shape);
    for (const At& c : cells) {
      out.shape->set(bestX + c.x - x0, bestY + c.y - y0, 0, c.value);
    }
  }
  out.fits = bestWhole;
  return out;
}

void setScratchBoard(Puzzle& scratch, tilted::Tray tray, const tilted::Placed& at) {
  tray.placement = tilted::Tray::Placement::Custom;
  tray.shiftX = at.shiftX;
  tray.shiftY = at.shiftY;
  const tilted::Layout lay = tilted::layout(tray);
  scratch.setTray(std::move(tray));
  fillTrayBoard(scratch.getShape(0), lay);
  scratch.getProblem(0).removeAllSolutions();
}

bool boardTakesNone(const SolveFailure& why) {
  return why.assembler == AssemblerError::TooManyUnits ||
         why.assembler == AssemblerError::CannotPlace;
}

// ---- the document -------------------------------------------------------------------

Result<Document> Document::newTilted(tilted::Tray tray, DocumentSettings settings) {
  if (!tray.valid()) {
    return fail(Errc::InvalidArgument, "the tray's settings are out of range");
  }
  tray = resolved(std::move(tray));
  auto puzzle = std::make_unique<Puzzle>(GridType(GridKind::Bricks));
  const tilted::Layout lay = tilted::layout(tray);
  puzzle->setTray(std::move(tray));
  const unsigned int board = puzzle->addShape(lay.sizeX, lay.sizeY, 1);
  fillTrayBoard(puzzle->getShape(board), lay);
  const unsigned int problem = puzzle->addProblem();
  puzzle->getProblem(problem).setResultId(*puzzle, board);
  Document d(std::move(puzzle), std::move(settings));
  // (the base is the new puzzle: the list is what was added)
  d.origin_ = ChangeOrigin::New;
  return d;
}

const tilted::Layout& Document::trayLayout() const {
  SL_ASSERT(tilted());
  if (!trayLayout_ || trayLayout_->first != trayOf(*puzzle_)) {
    trayLayout_ = std::make_unique<std::pair<tilted::Tray, tilted::Layout>>(
        trayOf(*puzzle_), tilted::layout(trayOf(*puzzle_)));
  }
  return trayLayout_->second;
}

const tilted::Placements& Document::trayPlacements() const {
  SL_ASSERT(tilted());
  if (!trayPlacements_ || trayPlacements_->first != trayOf(*puzzle_)) {
    trayPlacements_ = std::make_unique<std::pair<tilted::Tray, tilted::Placements>>(
        trayOf(*puzzle_), tilted::placements(trayOf(*puzzle_)));
  }
  return trayPlacements_->second;
}

bool Document::fitsTray(unsigned int index) const {
  if (!tilted() || index == 0) {
    return true;
  }
  return onTray(puzzle_->getShape(index), trayLayout());
}

Result<std::unique_ptr<Voxel>> Document::onTrayAfterTask(unsigned int shape, const Voxel& after,
                                                         ShapeTask task) const {
  const Voxel& before = puzzle_->getShape(shape);
  const bool nudge = isNudge(puzzle_->getGridType().getType(), task);
  std::optional<TrayFit> fit = fitToTray(after, cellsMiddle(nudge ? after : before), trayLayout());
  if (!fit || !fit->fits) {
    return fail(Errc::InvalidArgument, "the piece does not fit the board that way");
  }
  return std::move(fit->shape);
}

Result<void> Document::refuseTiltedBoard(unsigned int shape, const char* why) const {
  if (tilted() && shape == 0) {
    return fail(Errc::InvalidArgument, why);
  }
  return {};
}

bool Document::adoptTray() {
  const tilted::Tray& tray = trayOf(*puzzle_);
  const tilted::Layout lay = tilted::layout(tray);
  // every piece on the board's grid, before anything is changed
  std::vector<std::unique_ptr<Voxel>> fitted(puzzle_->getNumberOfShapes());
  for (unsigned int i = 1; i < puzzle_->getNumberOfShapes(); i++) {
    const Voxel& v = puzzle_->getShape(i);
    if (v.getX() == lay.sizeX && v.getY() == lay.sizeY && v.getZ() == 1) {
      continue;
    }
    std::optional<TrayFit> fit = fitToTray(v, cellsMiddle(v), lay);
    if (!fit) {
      return false;
    }
    fitted[i] = std::move(fit->shape);
  }
  // (the open report counts the shapes made to agree: the board added or
  // filled, each piece moved onto its grid)
  bool board = puzzle_->getNumberOfShapes() == 0;
  if (board) {
    (void)puzzle_->addShape(lay.sizeX, lay.sizeY, 1);
  }
  if (!isBoardOf(puzzle_->getShape(0), lay)) {
    fillTrayBoard(puzzle_->getShape(0), lay);
    board = true;
  }
  unsigned int refitted = board ? 1 : 0;
  for (unsigned int i = 1; i < puzzle_->getNumberOfShapes(); i++) {
    if (fitted[i]) {
      (void)puzzle_->replaceShape(i, std::move(fitted[i]));
      refitted++;
    }
  }
  openReport_.add(io::RepairKind::TrayRefit, refitted);
  return true;
}

void Document::dropTray() {
  puzzle_->setTray(std::nullopt);
  openNotice_ = "A shape of this puzzle does not fit its tilted tray: it was opened as a "
                "Brick puzzle, without the tray.";
  openReport_.add(io::RepairKind::TrayDropped);
}

Result<void> TrayEdits::setTray(tilted::Tray tray) {
  if (!d_.tilted()) {
    return fail(Errc::Unsupported, "the puzzle has no tilted tray");
  }
  if (Result<void> r = d_.checkNotSolving(); !r) {
    return r;
  }
  if (!tray.valid()) {
    return fail(Errc::InvalidArgument, "the tray's settings are out of range");
  }
  return applyTray(resolved(std::move(tray)), "Tilt & tolerance");
}

Result<unsigned int> TrayEdits::setTrayWalls(
    const std::vector<std::array<unsigned int, 2>>& squares, bool wall) {
  if (!d_.tilted()) {
    return fail(Errc::Unsupported, "the puzzle has no tilted tray");
  }
  if (Result<void> r = d_.checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  tilted::Tray next = trayOf(*d_.puzzle_);
  const std::size_t all = static_cast<std::size_t>(next.width) * next.height;
  if (next.walls.empty()) {
    next.walls.assign(all, 0);
  }
  unsigned int changed = 0;
  for (const std::array<unsigned int, 2>& sq : squares) {
    if (sq[0] >= next.width || sq[1] >= next.height) {
      return fail(Errc::InvalidArgument, "a square is outside the tray");
    }
    std::uint8_t& at = next.walls[(static_cast<std::size_t>(sq[1]) * next.width) + sq[0]];
    const std::uint8_t to = wall ? 1 : 0;
    changed += at != to ? 1 : 0;
    at = to;
  }
  if (std::find(next.walls.begin(), next.walls.end(), 1) == next.walls.end()) {
    next.walls.clear();
  }
  if (changed == 0) {
    return 0U;
  }
  if (Result<void> r = applyTray(resolved(std::move(next)), "Walls"); !r) {
    return std::unexpected(r.error());
  }
  return changed;
}

Result<void> TrayEdits::applyTray(tilted::Tray next, const char* label) {
  const tilted::Tray old = trayOf(*d_.puzzle_);
  if (next == old) {
    return {};
  }
  const tilted::Layout layOld = d_.trayLayout();
  const tilted::Layout layNew = tilted::layout(next);

  // every piece moved to the new board, near where it lay in the tray,
  // before anything is changed: a piece too large for it refuses
  const unsigned int count = d_.puzzle_->getNumberOfShapes();
  std::vector<std::unique_ptr<Voxel>> pieces(count);
  for (unsigned int i = 1; i < count; i++) {
    const Voxel& v = d_.puzzle_->getShape(i);
    std::optional<tilted::Point> want = cellsMiddle(v);
    if (want && v.getX() == layOld.sizeX && v.getY() == layOld.sizeY) {
      want = trayToBox(next, layNew, boxToTray(old, layOld, *want));
    }
    std::optional<TrayFit> fit = fitToTray(v, want, layNew);
    if (!fit) {
      return fail(Errc::InvalidArgument, d_.shapeLabelOf(i) +
                                             " is too large for the new board: make it smaller or "
                                             "delete it first");
    }
    pieces[i] = std::move(fit->shape);
  }

  Document::StepGuard g(d_, label);
  d_.touchWhole();
  d_.fitEnds_.clear();  // the boards a fit counted on are the old tray's
  d_.puzzle_->setTray(std::move(next));
  if (count == 0) {
    (void)d_.puzzle_->addShape(layNew.sizeX, layNew.sizeY, 1);
    d_.ids_.shapes.push_back(d_.newId());
  }
  fillTrayBoard(d_.puzzle_->getShape(0), layNew);
  for (unsigned int i = 1; i < count; i++) {
    (void)d_.puzzle_->replaceShape(i, std::move(pieces[i]));
  }
  for (unsigned int i = 0; i < d_.puzzle_->getNumberOfShapes(); i++) {
    d_.shapeChanged(i);
  }
  d_.lastChange_.shapes = d_.ids_.shapes;
  d_.lastChange_.problems = d_.ids_.problems;
  g.commit(kChangeShapes | kChangeProblems | kChangeTray | d_.lastChange_.what);
  return {};
}

// ---- trying every placement -----------------------------------------------------------

Result<unsigned int> TrayEdits::fitPlacementsStart(Id problem, const SolveOptions& options) {
  const Result<unsigned int> p = d_.problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (!d_.tilted()) {
    return fail(Errc::Unsupported, "the puzzle has no tilted tray");
  }
  if (Result<void> r = d_.checkProblemFree(*p); !r) {
    return std::unexpected(r.error());
  }
  if (d_.grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  const Problem& pr = d_.puzzle_->getProblem(*p);
  if (pr.getNumberOfPieces() == 0) {
    return fail(Errc::InvalidArgument, "the problem has no pieces");
  }
  const tilted::Placements& boards = d_.trayPlacements();
  d_.fitEnds_.erase(problem);
  d_.startJob<PlacementFit>(problem, d_.trayScratch(*p), boards, options);
  return static_cast<unsigned int>(boards.boards.size());
}

std::unique_ptr<Puzzle> Document::trayScratch(unsigned int problem) const {
  // A puzzle of the job's own. The shapes are only read here, as a run of
  // another problem reads them; this problem has no run.
  auto scratch = std::make_unique<Puzzle>(GridType(GridKind::Bricks));
  scratch->setTray(trayOf(*puzzle_));
  for (unsigned int c = 0; c < puzzle_->colorNumber(); c++) {
    const Rgb rgb = puzzle_->getColor(c);
    (void)scratch->addColor(rgb.r, rgb.g, rgb.b);
  }
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    (void)scratch->addShape(puzzle_->getShape(i).clone());
  }
  (void)scratch->addProblem(puzzle_->getProblem(problem));
  return scratch;
}

Result<void> TrayEdits::fitPlacementsStop(Id problem) {
  if (Result<unsigned int> p = d_.problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  PlacementFit* f = d_.job<PlacementFit>(problem);
  if (f == nullptr) {
    return fail(Errc::InvalidState, "the tray's placements are not being tried with the problem");
  }
  f->stop();
  return {};
}

Result<PlacementFitProgress> TrayEdits::fitPlacementsProgress(Id problem) const {
  if (Result<unsigned int> p = d_.problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  if (const PlacementFit* f = d_.job<PlacementFit>(problem)) {
    return f->progress();
  }
  const auto e = d_.fitEnds_.find(problem);
  return e == d_.fitEnds_.end() ? PlacementFitProgress{} : e->second;
}

bool TrayEdits::fittingPlacements(Id problem) const {
  return d_.jobs_.contains({problem, PlacementFit::kKind});
}

// ---- the other tilts (decision 0056) --------------------------------------------------

std::vector<TiltProgress> Document::otherTilts(Id problem, const Problem& read) const {
  std::vector<TiltProgress> out;
  if (!tilted()) {
    return out;
  }
  std::vector<TiltProgress> trying;
  if (const TiltFit* t = job<TiltFit>(problem)) {
    trying = t->progress().tilts;
  }
  for (const TiltSlope slope : otherTiltsOf(trayOf(*puzzle_))) {
    if (const TiltResult* r = read.otherTilt(slope)) {
      out.push_back(TiltProgress{slope, r->finished ? TiltState::Finished : TiltState::Stopped,
                                 r->boards, r->tried, r->assemblies, r->atLeast});
      continue;
    }
    const auto on = std::find_if(trying.begin(), trying.end(),
                                 [slope](const TiltProgress& t) { return t.slope == slope; });
    if (on == trying.end()) {
      out.push_back(TiltProgress{slope, TiltState::Waiting, 0, 0, 0, false});
      continue;
    }
    // a tilt the job has ended is Running until poll() has taken its result
    // in: only then are its assemblies the problem's
    TiltProgress told = *on;
    if (told.state == TiltState::Finished || told.state == TiltState::Stopped) {
      told.state = TiltState::Running;
    }
    out.push_back(told);
  }
  return out;
}

unsigned int Document::startTilts(unsigned int problem, const SolveOptions& options,
                                  const TiltLimits& limits) {
  Problem& pr = puzzle_->getProblem(problem);
  const Id id = ids_.problems[problem];
  // the tilts to try: those without a finished result, or every one
  const std::vector<TiltSlope> all = otherTiltsOf(trayOf(*puzzle_));
  std::vector<TiltSlope> todo;
  for (const TiltSlope slope : all) {
    const TiltResult* r = pr.otherTilt(slope);
    if (r == nullptr || !r->finished) {
      todo.push_back(slope);
    }
  }
  if (todo.empty()) {
    todo = all;
  }
  // what the problem holds of them goes, and so does a result of a tilt
  // that is none of the tray's other tilts (a file's)
  std::vector<TiltSlope> gone;
  for (const TiltResult& r : pr.otherTilts()) {
    if (std::find(todo.begin(), todo.end(), r.slope) != todo.end() ||
        std::find(all.begin(), all.end(), r.slope) == all.end()) {
      gone.push_back(r.slope);
    }
  }
  for (const TiltSlope slope : gone) {
    pr.clearOtherTilt(slope);
  }
  // the shapes as a run leaves them (their hotspots): the job's copies are
  // solved, and its assemblies are shown with the document's shapes
  if (!solving()) {
    prepareShapesForSolving();
  }
  tiltEnds_.erase(id);
  startJob<TiltFit>(id, trayScratch(problem), todo, options, limits);
  solveDirty_ = true;
  return static_cast<unsigned int>(todo.size());
}

Result<unsigned int> TrayEdits::tiltsStart(Id problem, const SolveOptions& options,
                                           const TiltLimits& limits) {
  const Result<unsigned int> p = d_.problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (!d_.tilted()) {
    return fail(Errc::Unsupported, "the puzzle has no tilted tray");
  }
  if (Result<void> r = d_.checkProblemFree(*p); !r) {
    return std::unexpected(r.error());
  }
  if (d_.grouping_) {
    return fail(Errc::InvalidState, "a group of edits is open");
  }
  if (d_.puzzle_->getProblem(*p).getNumberOfPieces() == 0) {
    return fail(Errc::InvalidArgument, "the problem has no pieces");
  }
  // The try's undo step, as a take-apart's (Document::analyseStart): the
  // problem as it is now, so that undo takes out the results poll() puts
  // in and gives back the ones they replaced. (The try the document starts
  // itself has none: it belongs to its solve's step.)
  Document::RunStepGuard step(d_, *p, Document::RunKind::Tilts);
  const unsigned int tilts = d_.startTilts(*p, options, limits);
  step.started = true;
  // news of its own: the step, the results of the tilts tried again that
  // went, and the tilts under way
  d_.lastChange_ = ChangeSet{0, {}, {problem}, {}, {}};
  d_.changed(kChangeSolutions | kChangeProblems);
  return tilts;
}

Result<void> TrayEdits::tiltsStop(Id problem) {
  if (Result<unsigned int> p = d_.problemIndex(problem); !p) {
    return std::unexpected(p.error());
  }
  TiltFit* t = d_.job<TiltFit>(problem);
  if (t == nullptr) {
    return fail(Errc::InvalidState, "the tray's other tilts are not being tried with the problem");
  }
  t->stop();
  return {};
}

Result<TiltFitProgress> TrayEdits::tiltsProgress(Id problem) const {
  const Result<unsigned int> p = d_.problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (const TiltFit* t = d_.job<TiltFit>(problem)) {
    return t->progress();
  }
  TiltFitProgress out;
  out.tilts = d_.readProblem(
      *p, [this, problem](const Problem& pr) { return d_.otherTilts(problem, pr); });
  for (const TiltProgress& t : out.tilts) {
    out.done += t.state == TiltState::Finished ? 1 : 0;
  }
  if (const auto e = d_.tiltEnds_.find(problem); e != d_.tiltEnds_.end()) {
    out.stopped = e->second.stopped;
    out.failure = e->second.failure;
  }
  return out;
}

bool TrayEdits::tryingTilts(Id problem) const {
  return d_.jobs_.contains({problem, TiltFit::kKind});
}

}  // namespace sl::app
