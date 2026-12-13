// SPDX-License-Identifier: GPL-3.0-or-later
// The document's commands, ported from the callbacks of the original GUI:
// src/gui/mainwindow.cpp (cb_NewShape, cb_DeleteShape, cb_CopyShape,
// cb_NameShape, cb_WeightChange, cb_ShapeColor, cb_ShapeExchange,
// cb_AddColor, cb_RemoveColor, cb_ChangeColor, cb_NewProblem,
// cb_DeleteProblem, cb_CopyProblem, cb_RenameProblem, cb_ProblemExchange,
// cb_ProbShapeExchange, cb_ShapeToResult, cb_AddShapeToProblem,
// cb_AddAllShapesToProblem, cb_RemoveShapeFromProblem,
// cb_SetShapeMinimumToZero, cb_RemoveAllShapesFromProblem, cb_SetAllRange,
// cb_ShapeGroup, cb_AllowColor, cb_DisallowColor, changeShape,
// changeProblem), src/gui/tooltabs.cpp (resizeSpace, cb_transform),
// src/gui/grideditor.cpp (the cell tools), src/gui/groupseditor.cpp,
// src/gui/mainwindow_solve.cpp (cb_DeleteSolutions, cb_DeleteDisasm,
// cb_DeleteAllDisasm) and src/gui/mainwindow_file.cpp
// (cb_AssembliesToShapes) and cb_SolverOptions (mainwindow_solve.cpp). Each command checks what it is given first and
// changes the document only then, so a refused command changes nothing.
#include "shapelogic/app/document.h"

#include "shapelogic/app/document_internal.h"
#include "shapelogic/app/solution_swaps.h"
#include "shapelogic/app/tray_board.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/grid/types.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/grid/voxel_table.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sl::app {

namespace {

Result<void> checkSize(unsigned int x, unsigned int y, unsigned int z) {
  if (x == 0 || y == 0 || z == 0) {
    return fail(Errc::InvalidArgument, "a shape needs at least one cell in each direction");
  }
  if (std::uint64_t{x} * y * z > kMaxShapeCells) {
    return fail(Errc::InvalidArgument, "the shape would be too large");
  }
  return {};
}

std::uint32_t packRgb(Rgb c) {
  return std::uint32_t{c.r} << 16 | std::uint32_t{c.g} << 8 | std::uint32_t{c.b};
}

}  // namespace

// Text that goes into the file: control characters other than tab,
// newline and carriage return are not well-formed XML 1.0 (and a name is
// an attribute, where a line break would come back as a space).
Result<void> checkText(std::string_view text, bool oneLine, std::string_view what) {
  for (const char c : text) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 0x20 && c != '\t' && c != '\n' && c != '\r') {
      return fail(Errc::InvalidArgument, std::string(what) + " cannot hold control characters");
    }
    if (oneLine && (c == '\n' || c == '\r')) {
      return fail(Errc::InvalidArgument, std::string(what) + " cannot hold a line break");
    }
  }
  return {};
}

// ---- notes ---------------------------------------------------------------------------

Result<void> Document::setNotes(const std::string& text) {
  if (Result<void> r = checkText(text, false, "the notes"); !r) {
    return r;
  }
  if (text == puzzle_->getComment()) {
    return {};
  }
  StepGuard g(*this, "Edit notes");
  touchNotes();
  puzzle_->setComment(text);
  g.commit(kChangeNotes);
  return {};
}

// ---- shapes ------------------------------------------------------------------------

Result<Id> Document::createShape(std::optional<std::array<unsigned int, 3>> size) {
  if (Result<void> r = checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  // a stacking puzzle's shapes are discs (cb_NewShape's stacking branch)
  if (stacking::isStacking(*puzzle_)) {
    if (size) {
      return fail(Errc::InvalidArgument,
                  "a stacking puzzle's shapes are discs: a new one has size 1, set its size "
                  "afterwards");
    }
    return addDisc();
  }
  const GridKind grid = puzzle_->getGridType().getType();
  std::array<unsigned int, 3> s{};
  if (tilted()) {
    // a tilted puzzle's shapes have the board's size
    const tilted::Layout& lay = trayLayout();
    s = {lay.sizeX, lay.sizeY, 1};
    if (size && *size != s) {
      return fail(Errc::InvalidArgument, "a tilted puzzle's shapes have the board's size");
    }
  } else if (size) {
    s = *size;
  } else {
    // sliding puzzles are mostly flat: a new shape is one layer, and may
    // be given more
    const unsigned int d = defaultShapeSize(grid);
    s = {d, d, grid == GridKind::Sliding ? 1U : d};
  }
  if (Result<void> r = checkSize(s[0], s[1], s[2]); !r) {
    return std::unexpected(r.error());
  }
  StepGuard g(*this, "New shape");
  touchAppendedShape();
  (void)puzzle_->addShape(s[0], s[1], s[2]);
  const Id id = newId();
  ids_.shapes.push_back(id);
  lastChange_.shapes = {id};
  g.commit(kChangeShapes);
  return id;
}

Result<Id> Document::duplicateShape(Id shape) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = refuseTiltedBoard(*s, "the board is made from the tray: it is not copied");
      !r) {
    return std::unexpected(r.error());
  }
  // a copy of a sliding start/goal shape is a start/goal shape of its own
  // with the next number (cb_CopyShape, which also gave it a problem)
  const bool startGoal =
      sliding::isSliding(*puzzle_) && sliding::isStartGoalShape(&puzzle_->getShape(*s));
  StepGuard g(*this, "Duplicate shape");
  if (startGoal) {
    touchWhole();
  } else {
    touchAppendedShape();
  }
  // a shape of its own: its uid and its saved states are not the original's
  std::unique_ptr<Voxel> duplicate = puzzle_->getShape(*s).clone();
  duplicate->renewUid();
  duplicate->setHistory({});
  const unsigned int copy = puzzle_->addShape(std::move(duplicate));
  const Id id = newId();
  ids_.shapes.push_back(id);
  lastChange_.shapes = {id};
  if (startGoal) {
    int next = 1;
    for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
      if (i != copy) {
        next = std::max(next, sliding::startGoalNumber(&puzzle_->getShape(i)) + 1);
      }
    }
    Voxel& v = puzzle_->getShape(copy);
    v.setName("sg:" + std::to_string(next) + ":" + sliding::startGoalUserName(&v));
    syncSliding();
  }
  g.commit(kChangeShapes | lastChange_.what);
  return id;
}

Result<void> Document::deleteShape(Id shape) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r =
          refuseTiltedBoard(*s, "the board is made from the tray: it is not deleted");
      !r) {
    return r;
  }
  StepGuard g(*this, "Delete shape");
  touchWhole();
  endSessions();
  const bool slidingPuzzle = sliding::isSliding(*puzzle_);
  if (slidingPuzzle) {
    // the marks of the start/goal shapes follow the shapes' numbers
    sliding::noteShapeRemoved(*puzzle_, *s);
  }
  // a problem that used the shape loses the solutions that place it
  // (Problem::removeShape counts its list as changed): told as solutions,
  // and what each lost as dropped
  std::vector<std::uint64_t> versions;
  std::vector<DroppedResults> before;
  versions.reserve(puzzle_->getNumberOfProblems());
  before.reserve(puzzle_->getNumberOfProblems());
  for (unsigned int i = 0; i < puzzle_->getNumberOfProblems(); i++) {
    versions.push_back(puzzle_->getProblem(i).solutionsVersion());
    before.push_back(resultsOf(i));
  }
  puzzle_->removeShape(*s);
  ids_.shapes.erase(ids_.shapes.begin() + static_cast<std::ptrdiff_t>(*s));
  for (unsigned int i = 0; i < puzzle_->getNumberOfProblems(); i++) {
    if (puzzle_->getProblem(i).solutionsVersion() != versions[i]) {
      lastChange_.what |= kChangeSolutions;
    }
  }
  if (slidingPuzzle) {
    syncSliding();
  }
  for (unsigned int i = 0; i < puzzle_->getNumberOfProblems(); i++) {
    noteDropped(before[i], i);
  }
  g.commit(kChangeShapes | kChangeProblems);
  return {};
}

Result<void> Document::moveShape(Id shape, unsigned int toIndex) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (toIndex >= puzzle_->getNumberOfShapes()) {
    return fail(Errc::InvalidArgument, "there is no such place in the list of shapes");
  }
  if (toIndex == *s) {
    return {};
  }
  if (tilted() && (*s == 0 || toIndex == 0)) {
    return fail(Errc::InvalidArgument, "the board stays above the pieces");
  }
  // a sliding puzzle's boards stay above its pieces
  if (sliding::isSliding(*puzzle_)) {
    unsigned int boards = 0;
    for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
      boards += sliding::isStartGoalShape(&puzzle_->getShape(i)) ? 1 : 0;
    }
    const bool board = sliding::isStartGoalShape(&puzzle_->getShape(*s));
    if (board ? toIndex >= boards : toIndex < boards) {
      return fail(Errc::InvalidArgument, "the boards stay above the pieces");
    }
  }
  StepGuard g(*this, "Move shape");
  touchWhole();
  endSessions();
  // one place at a time, as the buttons did: the problems follow each
  // swap; on a sliding puzzle so do the marks, and a stamped piece that
  // goes past the 255th place loses them (noteShapeSwap), which is told
  const bool slidingPuzzle = sliding::isSliding(*puzzle_);
  Id unmarked = 0;
  std::vector<Id> lostTrays;
  moveInList(*s, toIndex, [&](unsigned int at, unsigned int next) {
    if (slidingPuzzle) {
      const std::vector<unsigned int> lost = sliding::noteShapeSwap(*puzzle_, at, next);
      if (!lost.empty()) {
        // the shape going up is the one that crossed
        unmarked = ids_.shapes[std::min(at, next)];
        for (const unsigned int t : lost) {
          lostTrays.push_back(ids_.shapes[t]);
        }
      }
    }
    puzzle_->exchangeShapes(at, next);
    std::swap(ids_.shapes[at], ids_.shapes[next]);
  });
  if (!lostTrays.empty()) {
    slidingMarksLost(unmarked, lostTrays);
  } else if (slidingPuzzle) {
    // the boards are numbered by place, their problems named so
    syncSliding();
  }
  g.commit(kChangeShapes | kChangeProblems | lastChange_.what);
  return {};
}

Result<void> Document::renameShape(Id shape, std::string name) {
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  if (Result<void> r = checkText(name, true, "a name"); !r) {
    return r;
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  // a sliding start/goal shape keeps its "sg:<n>:": the name given is
  // the user's part (cb_NameShape)
  Voxel& named = puzzle_->getShape(*s);
  const bool startGoal = sliding::isSliding(*puzzle_) && sliding::isStartGoalShape(&named);
  // a piece named "sg:..." would become a start/goal shape at the next
  // sync (the original's cb_NameShape let it)
  if (sliding::isSliding(*puzzle_) && !startGoal && sliding::isReservedName(name)) {
    return fail(Errc::InvalidArgument,
                "a piece's name cannot begin with \"sg:\" or \"__sggoal:\" on a sliding puzzle");
  }
  // a board given the name it shows without one, or its problem's, keeps
  // none, so that the name follows its number
  if (startGoal &&
      (name == sliding::defaultStartGoalName(sliding::startGoalNumber(&named)) ||
       name == sliding::defaultStartGoalProblemName(sliding::startGoalNumber(&named)))) {
    name.clear();
  }
  if ((startGoal ? sliding::startGoalUserName(&named) : named.getName()) == name) {
    return {};
  }
  StepGuard g(*this, "Rename shape");
  touchShape(*s);
  if (startGoal) {
    sliding::setStartGoalUserName(&puzzle_->getShape(*s), name);
  } else {
    puzzle_->getShape(*s).setName(name);
  }
  lastChange_.shapes = {shape};
  g.commit(kChangeShapes);
  return {};
}

Result<void> Document::setShapeWeight(Id shape, int weight) {
  return editShapeField(
      shape, "Change weight", [weight](const Voxel&) -> Result<int> { return weight; },
      [](const Voxel& v) { return v.getWeight(); }, [](Voxel& v, int w) { v.setWeight(w); });
}

Result<void> Document::setShapeColor(Id shape, std::optional<std::uint32_t> rgb) {
  return editShapeField(
      shape, "Shape color",
      [rgb](const Voxel&) -> Result<int> {
        if (rgb && *rgb > 0xFFFFFF) {
          return fail(Errc::InvalidArgument, "a color is 0xRRGGBB");
        }
        return rgb ? static_cast<int>(*rgb) : -1;
      },
      [](const Voxel& v) { return v.getShapeColor(); },
      [](Voxel& v, int color) { v.setShapeColor(color); });
}

Result<unsigned int> Document::setShapeImage(Id shape, const ImageChoice& choice) {
  const std::vector<ImageLayer> one{{choice.bytes, choice.id, choice.fit, choice.src}};
  if (Result<void> r = setShapeImages(shape, one, choice.border); !r) {
    return std::unexpected(r.error());
  }
  const Voxel& v = puzzle_->getShape(*shapeIndex(shape));
  return static_cast<unsigned int>(
      bottomImage(choice.border ? v.getBorder().images : v.getImages()).id);
}

Result<void> Document::setShapeImages(Id shape, const std::vector<ImageLayer>& layers,
                                      bool border) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (!sliding::isSliding(*puzzle_)) {
    return fail(Errc::InvalidArgument, "only the shapes of a sliding puzzle show pictures");
  }
  // a board takes one too: it lies on the tray's floor (its filled and
  // variable cells), under the pieces
  const Voxel& v = puzzle_->getShape(*s);
  if (border) {
    if (!sliding::isStartGoalShape(&v)) {
      return fail(Errc::InvalidArgument, "only a board's tray has a border");
    }
  } else if (!layers.empty() && v.countState(Voxel::kEmpty) == v.getXYZ()) {
    return fail(Errc::InvalidArgument, "the shape has no cells to show a picture on");
  }
  if (layers.size() > kMaxShapeImages) {
    return fail(Errc::InvalidArgument, "a shape shows at most 16 pictures");
  }
  // each picture's size, to check the part shown against
  std::vector<ImageInfo> infos;
  for (const ImageLayer& layer : layers) {
    if (layer.bytes.has_value() == layer.id.has_value()) {
      return fail(Errc::InvalidArgument, "give either the picture's bytes or its id");
    }
    std::optional<ImageInfo> info;
    if (layer.bytes) {
      info = sniffImage(*layer.bytes);
      if (!info) {
        return fail(Errc::InvalidArgument,
                    "the picture is not a PNG or JPEG file of at most 8192 pixels a side");
      }
    } else if (const PuzzleImage* im = puzzle_->findImage(static_cast<int>(*layer.id))) {
      info = ImageInfo{im->type, im->width, im->height};
    } else {
      return fail(Errc::NotFound, "the puzzle has no picture " + std::to_string(*layer.id));
    }
    if (!overlapsPicture(layer.src, info->width, info->height)) {
      return fail(Errc::InvalidArgument, "the part shown must overlap the picture");
    }
    infos.push_back(*info);
  }

  StepGuard g(*this, layers.empty() ? "Remove image" : "Shape image");
  // over the whole tray for a border: the board's rectangle (the views add
  // the rim); else the shape's bounding box. Every picture of the stack
  // shares it.
  const std::array<int, 4> box =
      border ? std::array<int, 4>{0, 0, static_cast<int>(v.getX()), static_cast<int>(v.getY())}
             : std::array<int, 4>{static_cast<int>(v.boundX1()), static_cast<int>(v.boundY1()),
                                  static_cast<int>(v.boundX2() - v.boundX1() + 1),
                                  static_cast<int>(v.boundY2() - v.boundY1() + 1)};
  ShapeImages stack;
  for (std::size_t k = 0; k < layers.size(); k++) {
    const ImageLayer& layer = layers[k];
    ShapeImage image;
    // each layer has its bytes or its id (checked above)
    image.id = static_cast<int>(layer.bytes ? puzzle_->addImage(infos[k], *layer.bytes)
                                            : layer.id.value_or(0));
    image.fit = layer.fit;
    image.src = layer.src;
    image.box = box;
    stack.push_back(image);
  }
  if (border) {
    if (v.getBorder().images != stack) {
      touchShape(*s);
      TrayBorder b = v.getBorder();
      b.images = std::move(stack);
      puzzle_->getShape(*s).setBorder(b);
      lastChange_.shapes = {shape};
    }
  } else if (v.getImages() != stack) {
    touchShape(*s);
    puzzle_->getShape(*s).setImages(std::move(stack));
    lastChange_.shapes = {shape};
  }
  g.commit(kChangeShapes);
  return {};
}

Result<void> Document::clearShapeImage(Id shape, bool border) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  const Voxel& v = puzzle_->getShape(*s);
  if ((border ? v.getBorder().images : v.getImages()).empty()) {
    return {};
  }
  StepGuard g(*this, "Remove image");
  touchShape(*s);
  if (border) {
    TrayBorder b = v.getBorder();
    b.images.clear();
    puzzle_->getShape(*s).setBorder(b);
  } else {
    puzzle_->getShape(*s).setImages({});
  }
  lastChange_.shapes = {shape};
  g.commit(kChangeShapes);
  return {};
}

Result<void> Document::setTrayBorder(Id shape, const BorderChange& change) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  const Voxel& v = puzzle_->getShape(*s);
  if (!sliding::isSliding(*puzzle_) || !sliding::isStartGoalShape(&v)) {
    return fail(Errc::InvalidArgument, "only a sliding puzzle's board has a tray border");
  }
  if (change.color && *change.color && **change.color > 0xFFFFFF) {
    return fail(Errc::InvalidArgument, "a color is 0xRRGGBB");
  }
  if (change.thickness && *change.thickness > kMaxBorderThickness) {
    return fail(Errc::InvalidArgument, "a border is at most 10 voxels thick");
  }
  if (change.title && change.title->size() > kMaxBorderTitle) {
    return fail(Errc::InvalidArgument, "a tray's title is at most 200 bytes");
  }
  TrayBorder b = v.getBorder();
  b.enabled = change.enabled.value_or(b.enabled);
  b.corners = change.corners.value_or(b.corners);
  b.material = change.material.value_or(b.material);
  b.thickness = change.thickness.value_or(b.thickness);
  b.titlePlace = change.titlePlace.value_or(b.titlePlace);
  if (change.title) {
    // one line: a newline or a tab would not survive the file's attribute
    b.title = *change.title;
    for (char& c : b.title) {
      if (static_cast<unsigned char>(c) < 0x20) {
        c = ' ';
      }
    }
  }
  if (change.color) {
    b.color = *change.color ? static_cast<int>(**change.color) : -1;
  }
  if (b == v.getBorder()) {
    return {};
  }
  StepGuard g(*this, "Tray border");
  touchShape(*s);
  puzzle_->getShape(*s).setBorder(b);
  lastChange_.shapes = {shape};
  g.commit(kChangeShapes);
  return {};
}

Result<unsigned int> Document::editCells(Id shape, CellTool tool, Id color,
                                         std::uint8_t symmetry,
                                         const std::vector<CellEdit>& cells) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = refuseOnStacking("a stacking puzzle's shapes are discs: they are not edited by cells"); !r) {
    return std::unexpected(r.error());
  }
  if (Result<void> r = refuseTiltedBoard(
          *s, "the board's cells come from the tray's settings: they are not edited");
      !r) {
    return std::unexpected(r.error());
  }
  unsigned int colorNumber = 0;
  if (color != 0) {
    const Result<unsigned int> c = colorIndex(color);
    if (!c) {
      return std::unexpected(c.error());
    }
    colorNumber = *c + 1;
  }
  // on a copy first: an edit that changes nothing leaves no step
  std::unique_ptr<Voxel> v = puzzle_->getShape(*s).clone();
  // a sliding board's cells take its problems' starts and goals along
  std::vector<sliding::BoardEdit> board = beginBoardEdit(*s, *v);
  unsigned int n = app::editCells(*v, tool, colorNumber, symmetry, cells);
  for (sliding::BoardEdit& b : board) {
    sliding::readBoardTags(b, *v);
  }
  if (tilted()) {
    // a piece's cells lie on the board's whole cells
    n = keepOnTray(*v, puzzle_->getShape(*s), trayLayout());
  }
  if (n == 0) {
    return 0U;
  }
  StepGuard g(*this, "Edit cells");
  touchShape(*s);
  (void)puzzle_->replaceShape(*s, std::move(v));
  lastChange_.shapes = {shape};
  shapeChanged(*s);
  finishBoardEdit(board);
  g.commit(kChangeShapes | lastChange_.what);
  return n;
}

Result<unsigned int> Document::editBox(Id shape, CellTool tool, Id color, std::uint8_t symmetry,
                                       const CellBox& box) {
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = refuseOnStacking("a stacking puzzle's shapes are discs: they are not edited by cells"); !r) {
    return std::unexpected(r.error());
  }
  // the box clamped to the space (setLayer)
  const Voxel& v = puzzle_->getShape(*s);
  const int x1 = std::max(std::min(box.x1, box.x2), 0);
  const int y1 = std::max(std::min(box.y1, box.y2), 0);
  const int z1 = std::max(std::min(box.z1, box.z2), 0);
  const int x2 = std::min(std::max(box.x1, box.x2), asInt(v.getX()) - 1);
  const int y2 = std::min(std::max(box.y1, box.y2), asInt(v.getY()) - 1);
  const int z2 = std::min(std::max(box.z1, box.z2), asInt(v.getZ()) - 1);
  std::vector<CellEdit> cells;
  for (int z = z1; z <= z2; z++) {
    for (int x = x1; x <= x2; x++) {
      for (int y = y1; y <= y2; y++) {
        cells.push_back(CellEdit{x, y, z});
      }
    }
  }
  return editCells(shape, tool, color, symmetry, cells);
}

Result<void> Document::resizeShape(Id shape, unsigned int x, unsigned int y, unsigned int z,
                                   bool toAll) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking puzzle's shapes are discs: their size follows the disc's");
      !r) {
    return r;
  }
  if (tilted()) {
    return fail(Errc::InvalidArgument,
                "a tilted puzzle's shapes have the board's size: change the tray's size");
  }
  const unsigned int factor = sizeUnit(puzzle_->getGridType().getType());
  if (Result<void> r = checkSize(factor * x, factor * y, factor * z); !r) {
    return r;
  }
  const Voxel& sel = puzzle_->getShape(*s);

  // the new size of every shape (resizeSpace)
  std::vector<std::array<unsigned int, 3>> sizes(puzzle_->getNumberOfShapes());
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    const Voxel& v = puzzle_->getShape(i);
    sizes[i] = {v.getX(), v.getY(), v.getZ()};
  }
  if (toAll) {
    // the others grow by as much as this one does (never shrink), to a
    // multiple of the unit
    const int dx = std::max(asInt(factor * x) - asInt(sel.getX()), 0);
    const int dy = std::max(asInt(factor * y) - asInt(sel.getY()), 0);
    const int dz = std::max(asInt(factor * z) - asInt(sel.getZ()), 0);
    for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
      const Voxel& v = puzzle_->getShape(i);
      const auto round = [factor](int n) {
        const int f = asInt(factor);
        return asUnsigned(f * ((std::max(n, 1) + f - 1) / f));
      };
      sizes[i] = {round(asInt(v.getX()) + dx), round(asInt(v.getY()) + dy),
                  round(asInt(v.getZ()) + dz)};
      if (Result<void> r = checkSize(sizes[i][0], sizes[i][1], sizes[i][2]); !r) {
        return r;
      }
    }
  }
  // this one always, also to shrink it with "apply to all" on
  sizes[*s] = {factor * x, factor * y, factor * z};
  StepGuard g(*this, "Resize");
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    Voxel& v = puzzle_->getShape(i);
    if (sizes[i][0] == v.getX() && sizes[i][1] == v.getY() && sizes[i][2] == v.getZ()) {
      continue;
    }
    touchShape(i);
    // a sliding board keeps the starts and goals that still have their cells
    std::vector<sliding::BoardEdit> board = beginBoardEdit(i, v);
    v.resize(sizes[i][0], sizes[i][1], sizes[i][2], 0);
    for (sliding::BoardEdit& b : board) {
      sliding::readBoardTags(b, v);
    }
    lastChange_.shapes.push_back(ids_.shapes[i]);
    shapeChanged(i);
    finishBoardEdit(board);
  }
  g.commit(kChangeShapes | lastChange_.what);
  return {};
}

Result<TaskOutcome> Document::shapeTask(Id shape, ShapeTask task, bool toAll) {
  const Result<unsigned int> s = editableShape(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking puzzle's shapes are discs: the tool tabs do not change them");
      !r) {
    return std::unexpected(r.error());
  }
  if (Result<void> r = refuseTiltedBoard(
          *s, "the board is made from the tray's settings: the tools do not change it");
      !r) {
    return std::unexpected(r.error());
  }
  const bool onTilted = tilted();
  if (onTilted && task == ShapeTask::Minimize) {
    return fail(Errc::InvalidArgument, "a tilted puzzle's shapes have the board's size");
  }
  const GridKind grid = puzzle_->getGridType().getType();
  const std::vector<ShapeTaskInfo> set = taskSet(grid);
  const auto info = std::find_if(set.begin(), set.end(),
                                 [task](const ShapeTaskInfo& t) { return t.task == task; });
  if (info == set.end()) {
    return fail(Errc::Unsupported, "this grid has no such shape operation");
  }
  // the shapes it applies to
  std::vector<unsigned int> which;
  if (toAll && info->toAll && !onTilted) {
    for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
      which.push_back(i);
    }
  } else {
    which.push_back(*s);
  }

  // on copies: a nudge that would push a shape out of the grid refuses
  // the whole command
  std::vector<std::unique_ptr<Voxel>> copies;
  copies.reserve(which.size());
  for (const unsigned int i : which) {
    copies.push_back(puzzle_->getShape(i).clone());
  }
  // a sliding board's cells take its problems' starts and goals along
  std::vector<std::vector<sliding::BoardEdit>> boards;
  boards.reserve(which.size());
  for (std::size_t k = 0; k < which.size(); k++) {
    boards.push_back(beginBoardEdit(which[k], *copies[k]));
  }
  const auto readTags = [&boards, &copies](std::size_t k) {
    for (sliding::BoardEdit& b : boards[k]) {
      sliding::readBoardTags(b, *copies[k]);
    }
  };
  TaskOutcome mine;
  std::vector<bool> changedShape(which.size(), false);
  if (task == ShapeTask::Minimize) {
    std::vector<Voxel*> all;
    all.reserve(copies.size());
    for (std::unique_ptr<Voxel>& c : copies) {
      all.push_back(c.get());
    }
    minimizeShapes(all);
    for (std::size_t k = 0; k < which.size(); k++) {
      readTags(k);
      const Voxel& before = puzzle_->getShape(which[k]);
      const Voxel& after = *copies[k];
      changedShape[k] = !(after == before) || after.getHx() != before.getHx() ||
                        after.getHy() != before.getHy() || after.getHz() != before.getHz();
      if (which[k] == *s) {
        mine.changed = changedShape[k];
      }
    }
  } else {
    for (std::size_t k = 0; k < which.size(); k++) {
      Result<TaskOutcome> o = applyTask(*copies[k], task);
      readTags(k);
      if (!o) {
        return std::unexpected(o.error());
      }
      if (onTilted) {
        Result<std::unique_ptr<Voxel>> fit = onTrayAfterTask(which[k], *copies[k], task);
        if (!fit) {
          return std::unexpected(fit.error());
        }
        o->changed = !(**fit == puzzle_->getShape(which[k]));
        copies[k] = std::move(*fit);
      }
      changedShape[k] = o->changed;
      if (which[k] == *s) {
        mine = *o;
      }
    }
  }

  StepGuard g(*this, std::string(info->label));
  for (std::size_t k = 0; k < which.size(); k++) {
    if (!changedShape[k]) {
      continue;
    }
    touchShape(which[k]);
    (void)puzzle_->replaceShape(which[k], std::move(copies[k]));
    lastChange_.shapes.push_back(ids_.shapes[which[k]]);
    shapeChanged(which[k]);
    finishBoardEdit(boards[k]);
  }
  g.commit(kChangeShapes | lastChange_.what);
  return mine;
}

Result<mesh::DrawMesh> Document::shapeTaskPreview(Id shape, ShapeTask task) const {
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking puzzle's shapes are discs: the tool tabs do not change them");
      !r) {
    return std::unexpected(r.error());
  }
  const std::vector<ShapeTaskInfo> set = taskSet(puzzle_->getGridType().getType());
  if (std::none_of(set.begin(), set.end(),
                   [task](const ShapeTaskInfo& t) { return t.task == task; })) {
    return fail(Errc::Unsupported, "this grid has no such shape operation");
  }
  if (Result<void> r = refuseTiltedBoard(
          *s, "the board is made from the tray's settings: the tools do not change it");
      !r) {
    return std::unexpected(r.error());
  }
  if (tilted() && task == ShapeTask::Minimize) {
    return fail(Errc::InvalidArgument, "a tilted puzzle's shapes have the board's size");
  }
  std::unique_ptr<Voxel> copy = puzzle_->getShape(*s).clone();
  if (task == ShapeTask::Minimize) {
    minimizeShapes({copy.get()});
  } else if (const Result<TaskOutcome> o = applyTask(*copy, task); !o) {
    return std::unexpected(o.error());
  }
  // a tilted puzzle's piece as the task will leave it: on whole cells
  if (tilted()) {
    Result<std::unique_ptr<Voxel>> fit = onTrayAfterTask(*s, *copy, task);
    if (!fit) {
      return std::unexpected(fit.error());
    }
    copy = std::move(*fit);
  }
  return mesh::shapeDrawMesh(*copy, mesh::MeshStyle::Drawing);
}

// ---- colors -----------------------------------------------------------------------

Result<Id> Document::addColor(Rgb rgb) {
  if (Result<void> r = checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  if (puzzle_->colorNumber() >= Puzzle::kMaxColors) {
    return fail(Errc::InvalidArgument, "a puzzle has at most 63 colors");
  }
  StepGuard g(*this, "New color");
  touchWhole();
  endSessions();
  (void)puzzle_->addColor(rgb.r, rgb.g, rgb.b);
  // pieces of the new color may go on cells of it
  const unsigned int col = puzzle_->colorNumber();
  for (unsigned int p = 0; p < puzzle_->getNumberOfProblems(); p++) {
    puzzle_->getProblem(p).allowPlacement(*puzzle_, col, col);
  }
  const Id id = newId();
  ids_.colors.push_back(id);
  g.commit(kChangeColors | kChangeProblems);
  return id;
}

Result<void> Document::editColor(Id color, Rgb rgb) {
  const Result<unsigned int> c = colorIndex(color);
  if (!c) {
    return std::unexpected(c.error());
  }
  if (packRgb(puzzle_->getColor(*c)) == packRgb(rgb)) {
    return {};
  }
  // only how it looks: allowed while solving
  StepGuard g(*this, "Change color");
  touchColor(*c);
  puzzle_->changeColor(*c, rgb.r, rgb.g, rgb.b);
  g.commit(kChangeColors);
  return {};
}

Result<void> Document::deleteColor(Id color) {
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  const Result<unsigned int> c = colorIndex(color);
  if (!c) {
    return std::unexpected(c.error());
  }
  const unsigned int col = *c + 1;
  StepGuard g(*this, "Delete color");
  touchWhole();
  endSessions();
  // the shapes using it change (changeColor)
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    const Voxel& v = puzzle_->getShape(i);
    for (unsigned int j = 0; j < v.getXYZ(); j++) {
      if (v.getColor(j) == col) {
        shapeChanged(i);
        break;
      }
    }
  }
  puzzle_->removeColor(col);
  ids_.colors.erase(ids_.colors.begin() + static_cast<std::ptrdiff_t>(*c));
  g.commit(kChangeColors | kChangeShapes | kChangeProblems | lastChange_.what);
  return {};
}

// ---- problems ----------------------------------------------------------------------

// A problem added at the end moves no other (Puzzle keeps each where it
// is), so the sessions go on: allowed while solving (decision 0011).

Result<Id> Document::createProblem() {
  // the original grayed New, Copy and Delete problem out on a sliding
  // puzzle, whose problems followed its start/goal shapes; here the user
  // makes them and chooses a board as the result, with the color rules
  // every grid starts with.
  StepGuard g(*this, "New problem");
  touchAppendedProblem();
  const unsigned int p = puzzle_->addProblem();
  for (unsigned int c = 0; c < puzzle_->colorNumber(); c++) {
    puzzle_->getProblem(p).allowPlacement(*puzzle_, c + 1, c + 1);
  }
  // a tilted puzzle's result is its board
  if (tilted() && puzzle_->getNumberOfShapes() > 0) {
    puzzle_->getProblem(p).setResultId(*puzzle_, 0);
  }
  const Id id = newId();
  ids_.problems.push_back(id);
  lastChange_.problems = {id};
  g.commit(kChangeProblems);
  return id;
}

Result<Id> Document::duplicateProblem(Id problem) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  StepGuard g(*this, "Duplicate problem");
  touchAppendedProblem();
  // its definition, read while its solve does not write it (a run
  // writes only the counts, solutions and position, which are not copied)
  (void)puzzle_->appendProblem(
      readProblem(*p, [](const Problem& pr) { return pr.copyDefinition(); }));
  const Id id = newId();
  ids_.problems.push_back(id);
  lastChange_.problems = {id};
  g.commit(kChangeProblems);
  return id;
}

Result<void> Document::deleteProblem(Id problem) {
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  StepGuard g(*this, "Delete problem");
  touchWhole();
  endSessions();
  puzzle_->removeProblem(*p);
  ids_.problems.erase(ids_.problems.begin() + static_cast<std::ptrdiff_t>(*p));
  g.commit(kChangeProblems);
  return {};
}

Result<void> Document::moveProblem(Id problem, unsigned int toIndex) {
  if (Result<void> r = checkNotSolving(); !r) {
    return r;
  }
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (toIndex >= puzzle_->getNumberOfProblems()) {
    return fail(Errc::InvalidArgument, "there is no such place in the list of problems");
  }
  if (toIndex == *p) {
    return {};
  }
  StepGuard g(*this, "Move problem");
  touchWhole();
  endSessions();
  moveInList(*p, toIndex, [this](unsigned int at, unsigned int next) {
    puzzle_->exchangeProblems(at, next);
    std::swap(ids_.problems[at], ids_.problems[next]);
  });
  g.commit(kChangeProblems);
  return {};
}

Result<void> Document::renameProblem(Id problem, const std::string& name) {
  return editProblemField(
      problem, "Rename problem",
      [&name](const Problem&) -> Result<std::string> {
        if (Result<void> r = checkText(name, true, "a name"); !r) {
          return std::unexpected(r.error());
        }
        return name;
      },
      [](const Problem& pr) -> const std::string& { return pr.getName(); },
      [](Problem& pr, const std::string& to) { pr.setName(to); });
}

Result<void> Document::setResult(Id problem, Id shape) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return r;
  }
  // a sliding problem's result is a board, whose stamped pieces become
  // its parts
  const bool slidingPuzzle = sliding::isSliding(*puzzle_);
  if (slidingPuzzle && !sliding::isStartGoalShape(&puzzle_->getShape(*s))) {
    return fail(Errc::InvalidArgument, "a sliding problem's result is a board");
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking problem has a rod set, not a result: set its start/goal rods");
      !r) {
    return r;
  }
  if (tilted() && *s != 0) {
    return fail(Errc::InvalidArgument, "a tilted puzzle's result is its board");
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (pr.resultValid() && pr.getResultId() == *s && pr.getShapeMaximum(*s) == 0) {
    return {};
  }
  StepGuard g(*this, "Set result");
  touchProblem(*p);
  // a piece no more
  pr.setShapeMaximum(*puzzle_, *s, 0);
  // a sliding problem takes the starts and goals that fit the new board
  // along (changeBoard)
  std::vector<unsigned int> lost;
  if (slidingPuzzle) {
    lost = sliding::changeBoard(*puzzle_, *p, *s);
  } else {
    pr.setResultId(*puzzle_, *s);
  }
  endSession(*p);
  lastChange_.problems = {problem};
  if (slidingPuzzle) {
    syncSliding();
    if (!lost.empty()) {
      std::string names;
      for (const unsigned int piece : lost) {
        names += (names.empty() ? "" : ", ") + sliding::shapeLabel(*puzzle_, piece);
      }
      lastChange_.notice = "The starts and goals that do not fit the new board were removed: " +
                           names + ".";
    }
  }
  g.commit(kChangeProblems | kChangeSolutions | lastChange_.what);
  return {};
}

Result<void> Document::clearResult(Id problem) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking problem has a rod set, not a result: set its start/goal rods");
      !r) {
    return r;
  }
  if (tilted()) {
    return fail(Errc::InvalidArgument, "a tilted puzzle's result is its board");
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (!pr.resultValid()) {
    return {};
  }
  StepGuard g(*this, "Clear result");
  touchProblem(*p);
  pr.clearResult();
  endSession(*p);
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::setPieceCount(Id problem, Id shape, unsigned int min, unsigned int max) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return r;
  }
  if (Result<void> r = refuseOnStacking("a stacking problem's discs follow its stacks: place them on its rods"); !r) {
    return r;
  }
  if (min > max) {
    return fail(Errc::InvalidArgument, "the minimum is above the maximum");
  }
  if (max > kMaxPartCount) {
    return fail(Errc::InvalidArgument, kPartFullText);
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (max > 0 && pr.resultValid() && pr.getResultId() == *s) {
    return fail(Errc::InvalidArgument, "the result cannot be a piece");
  }
  if (max > 0 && sliding::isSliding(*puzzle_) &&
      sliding::isStartGoalShape(&puzzle_->getShape(*s))) {
    return fail(Errc::InvalidArgument, "a board cannot be a piece");
  }
  if (max > 0) {
    if (Result<void> r = refuseTiltedBoard(*s, "the board cannot be a piece"); !r) {
      return r;
    }
  }
  if (pr.getShapeMinimum(*s) == min && pr.getShapeMaximum(*s) == max) {
    return {};
  }
  // a copy for each of its starts and goals on the problem's board; a
  // piece taken out of the puzzle takes its starts and goals along
  const bool unstamp = max == 0 && slidingRequired(*p, *s);
  if (const unsigned int placed =
          sliding::isSliding(*puzzle_) ? sliding::stampedCopies(*puzzle_, pr, *s) : 0;
      !unstamp && min < placed) {
    return fail(Errc::InvalidArgument,
                shapeLabelOf(*s) + " has " + std::to_string(placed) +
                    (placed == 1 ? " copy" : " copies") +
                    " placed at its start or goal on this problem's board: take one off first");
  }
  StepGuard g(*this, "Piece count");
  if (unstamp) {
    // as clearStampAt does: the marks are the problem's, the parts follow them
    touchWhole();
    (void)sliding::clearStamp(&pr.editSlideMarks(), *s, false);
    (void)sliding::clearStamp(&pr.editSlideMarks(), *s, true);
    pr.setShapeMaximum(*puzzle_, *s, 0);
    syncSliding();
    problemChanged(*p);
    g.commit(kChangeProblems | kChangeSolutions);
    return {};
  }
  touchProblem(*p);
  pr.setShapeMaximum(*puzzle_, *s, max);
  if (max > 0) {
    pr.setShapeMinimum(*puzzle_, *s, min);
  }
  endSession(*p);
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::addPiece(Id problem, Id shape) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  const Problem& pr = puzzle_->getProblem(*p);
  return setPieceCount(problem, shape, pr.getShapeMinimum(*s) + 1, pr.getShapeMaximum(*s) + 1);
}

Result<void> Document::removePiece(Id problem, Id shape) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  const Problem& pr = puzzle_->getProblem(*p);
  const unsigned int min = pr.getShapeMinimum(*s);
  const unsigned int max = pr.getShapeMaximum(*s);
  return setPieceCount(problem, shape, min > 0 ? min - 1 : 0, max > 0 ? max - 1 : 0);
}

Result<void> Document::setRangeAll(Id problem, unsigned int min, unsigned int max) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (Result<void> r = refuseOnStacking("a stacking problem's discs follow its stacks: place them on its rods"); !r) {
    return r;
  }
  // the bulk range window: a maximum below the minimum is raised to it
  max = std::max(max, min);
  if (max > kMaxPartCount) {
    return fail(Errc::InvalidArgument, kPartFullText);
  }
  Problem& pr = puzzle_->getProblem(*p);
  // the parts as they are now: a maximum of 0 removes a part; a sliding
  // piece with a start or goal keeps its count. Those whose range is
  // another: with none, nothing changes, and the problem keeps its
  // solutions (the change audit, cleanup item 19.2).
  std::vector<unsigned int> shapes;
  for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
    if (!slidingRequired(*p, pr.getShapeIdOfPart(i)) &&
        (pr.getPartMaximum(i) != max || pr.getPartMinimum(i) != min)) {
      shapes.push_back(pr.getShapeIdOfPart(i));
    }
  }
  if (shapes.empty()) {
    return {};
  }
  StepGuard g(*this, "Set range for all pieces");
  problemChanged(*p);
  for (const unsigned int s : shapes) {
    pr.setShapeMaximum(*puzzle_, s, max);
    if (max > 0) {
      pr.setShapeMinimum(*puzzle_, s, min);
    }
  }
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::addOneOfEach(Id problem) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (Result<void> r = refuseOnStacking("a stacking problem's discs follow its stacks: place them on its rods"); !r) {
    return r;
  }
  Problem& pr = puzzle_->getProblem(*p);
  // not the result, nor a sliding piece with a start or goal, nor a board
  const auto takes = [&](unsigned int j) {
    return !((pr.resultValid() && j == pr.getResultId()) || slidingRequired(*p, j) ||
             (sliding::isSliding(*puzzle_) && sliding::isStartGoalShape(&puzzle_->getShape(j))));
  };
  for (unsigned int j = 0; j < puzzle_->getNumberOfShapes(); j++) {
    if (takes(j) && pr.getShapeMaximum(j) >= kMaxPartCount) {
      return fail(Errc::InvalidArgument, kPartFullText);
    }
  }
  StepGuard g(*this, "Add one of each");
  touchProblem(*p);
  for (unsigned int j = 0; j < puzzle_->getNumberOfShapes(); j++) {
    if (!takes(j)) {
      continue;
    }
    pr.setShapeMaximum(*puzzle_, j, pr.getShapeMaximum(j) + 1);
    pr.setShapeMinimum(*puzzle_, j, pr.getShapeMinimum(j) + 1);
  }
  endSession(*p);
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::removeAllPieces(Id problem) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking problem's discs follow its stacks: clear its start or goal rods");
      !r) {
    return r;
  }
  // a sliding piece with a start or goal stays
  std::vector<bool> keep(puzzle_->getNumberOfShapes());
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    keep[i] = slidingRequired(*p, i);
  }
  // no piece to take out (none, or every one stays): nothing changes, and
  // the problem keeps its solutions (the change audit, cleanup item 19.2)
  Problem& pr = puzzle_->getProblem(*p);
  bool any = false;
  for (unsigned int i = 0; i < pr.getNumberOfParts() && !any; i++) {
    any = !keep[pr.getShapeIdOfPart(i)];
  }
  if (!any) {
    return {};
  }
  StepGuard g(*this, "Remove all pieces");
  problemChanged(*p);
  for (unsigned int i = 0; i < puzzle_->getNumberOfShapes(); i++) {
    if (!keep[i]) {
      pr.setShapeMaximum(*puzzle_, i, 0);
    }
  }
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::movePart(Id problem, Id shape, int delta) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return r;
  }
  if (Result<void> r = refuseOnStacking(
          "a stacking problem's discs are moved on their rods, not in its list of pieces");
      !r) {
    return r;
  }
  Problem& pr = puzzle_->getProblem(*p);
  unsigned int current = 0;
  while (current < pr.getNumberOfParts() && pr.getShapeIdOfPart(current) != *s) {
    current++;
  }
  if (current >= pr.getNumberOfParts()) {
    return fail(Errc::InvalidArgument, "the shape is no piece of the problem");
  }
  const int other = asInt(current) + delta;
  if (delta != -1 && delta != 1) {
    return fail(Errc::InvalidArgument, "a part moves one place at a time");
  }
  if (other < 0 || other >= asInt(pr.getNumberOfParts())) {
    return fail(Errc::InvalidArgument, "the part cannot move further");
  }
  StepGuard g(*this, "Move part");
  touchProblem(*p);
  pr.exchangeParts(current, asUnsigned(other));
  endSession(*p);
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::setGroupCount(Id problem, Id shape, unsigned int group,
                                     unsigned int count) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return r;
  }
  if (sliding::isSliding(*puzzle_)) {
    return fail(Errc::InvalidArgument, "sliding puzzles have no piece groups");
  }
  if (Result<void> r = refuseOnStacking("stacking puzzles have no piece groups"); !r) {
    return r;
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (pr.getShapeMaximum(*s) == 0) {
    return fail(Errc::InvalidArgument, "the shape is no piece of the problem");
  }
  if (group == 0 || group > kMaxPartGroup || count > kMaxPartCount) {
    return fail(Errc::InvalidArgument, "groups are numbered from 1");
  }
  StepGuard g(*this, "Group");
  touchProblemSettings(*p);
  pr.setPartGroup(pr.getPartIdForShape(*s), static_cast<unsigned short>(group),
                  static_cast<unsigned short>(count));
  endSession(*p);
  lastChange_.problems = {problem};
  // a group is part of the definition: the solutions and the solve's
  // results stay as they are
  g.commit(kChangeProblems);
  return {};
}

Result<void> Document::setGroup(Id problem, Id shape, unsigned int group) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> s = shapeIndex(shape);
  if (!s) {
    return std::unexpected(s.error());
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return r;
  }
  if (sliding::isSliding(*puzzle_)) {
    return fail(Errc::InvalidArgument, "sliding puzzles have no piece groups");
  }
  if (Result<void> r = refuseOnStacking("stacking puzzles have no piece groups"); !r) {
    return r;
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (pr.getShapeMaximum(*s) == 0) {
    return fail(Errc::InvalidArgument, "the shape is no piece of the problem");
  }
  if (group > kMaxPartGroup) {
    return fail(Errc::InvalidArgument, "no such group");
  }
  const unsigned int part = pr.getPartIdForShape(*s);
  StepGuard g(*this, "Group");
  touchProblemSettings(*p);
  // out of every group it is in, then all its pieces into this one
  while (pr.getNumberOfPartGroups(part) > 0) {
    pr.setPartGroup(part, pr.getPartGroupId(part, 0), 0);
  }
  if (group != 0) {
    pr.setPartGroup(part, static_cast<unsigned short>(group),
                    static_cast<unsigned short>(pr.getPartMaximum(part)));
  }
  endSession(*p);
  lastChange_.problems = {problem};
  // a group is part of the definition: the solutions and the solve's
  // results stay as they are
  g.commit(kChangeProblems);
  return {};
}

Result<void> Document::deleteGroup(Id problem, unsigned int group) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  if (sliding::isSliding(*puzzle_)) {
    return fail(Errc::InvalidArgument, "sliding puzzles have no piece groups");
  }
  if (Result<void> r = refuseOnStacking("stacking puzzles have no piece groups"); !r) {
    return r;
  }
  Problem& pr = puzzle_->getProblem(*p);
  StepGuard g(*this, "Delete group");
  for (unsigned int part = 0; part < pr.getNumberOfParts(); part++) {
    for (unsigned int k = 0; k < pr.getNumberOfPartGroups(part); k++) {
      if (pr.getPartGroupId(part, k) == group) {
        touchProblemSettings(*p);
        pr.setPartGroup(part, static_cast<unsigned short>(group), 0);
        endSession(*p);
        break;
      }
    }
  }
  lastChange_.problems = {problem};
  // a group is part of the definition: the solutions and the solve's
  // results stay as they are
  g.commit(kChangeProblems);
  return {};
}

Result<void> Document::setColorRule(Id problem, Id pieceColor, Id resultColor, bool allowed) {
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  const Result<unsigned int> pc = colorIndex(pieceColor);
  if (!pc) {
    return std::unexpected(pc.error());
  }
  const Result<unsigned int> rc = colorIndex(resultColor);
  if (!rc) {
    return std::unexpected(rc.error());
  }
  if (Result<void> r = checkProblemFree(*p); !r) {
    return r;
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (pr.placementAllowed(*puzzle_, *pc + 1, *rc + 1) == allowed) {
    return {};
  }
  StepGuard g(*this, allowed ? "Allow color" : "Disallow color");
  problemChanged(*p);
  if (allowed) {
    pr.allowPlacement(*puzzle_, *pc + 1, *rc + 1);
  } else {
    pr.disallowPlacement(*puzzle_, *pc + 1, *rc + 1);
  }
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::setColorRules(Id problem, ColorPreset preset) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  Problem& pr = puzzle_->getProblem(*p);
  const unsigned int n = puzzle_->colorNumber();
  const auto allowed = [preset](unsigned int a, unsigned int b) {
    return preset == ColorPreset::AllowAll || (preset == ColorPreset::EachOnItself && a == b);
  };
  // the rules as they are: nothing changes, and the problem keeps its
  // solutions (the change audit, cleanup item 19.2)
  bool any = false;
  for (unsigned int a = 1; a <= n && !any; a++) {
    for (unsigned int b = 1; b <= n && !any; b++) {
      any = pr.placementAllowed(*puzzle_, a, b) != allowed(a, b);
    }
  }
  if (!any) {
    return {};
  }
  StepGuard g(*this, "Color rules");
  problemChanged(*p);
  for (unsigned int a = 1; a <= n; a++) {
    for (unsigned int b = 1; b <= n; b++) {
      const bool allow = allowed(a, b);
      if (allow) {
        pr.allowPlacement(*puzzle_, a, b);
      } else {
        pr.disallowPlacement(*puzzle_, a, b);
      }
    }
  }
  lastChange_.problems = {problem};
  g.commit(kChangeProblems | kChangeSolutions);
  return {};
}

Result<void> Document::setSolverOptions(Id problem,
                                        const std::map<std::string, std::string>& options) {
  // only stored: the solve and the solutions stay
  using Options = std::map<std::string, std::string>;
  return editProblemField(
      problem, "Solver options",
      [&options](const Problem&) -> Result<Options> { return options; },
      [](const Problem& pr) -> const Options& { return pr.getSolverOptions(); },
      [](Problem& pr, const Options& to) { pr.setSolverOptions(to); });
}

// ---- solutions ---------------------------------------------------------------------

Result<void> Document::deleteSolutions(Id problem, SolutionsToDelete which, Id solution,
                                       const SwapsToDelete& swaps) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  Problem& pr = puzzle_->getProblem(*p);
  if (which == SolutionsToDelete::Swaps2 || which == SolutionsToDelete::Swaps3) {
    return deleteSwaps(problem, *p, which == SolutionsToDelete::Swaps2 ? 2 : 3, swaps);
  }
  unsigned int sol = 0;
  if (which == SolutionsToDelete::One || which == SolutionsToDelete::Before ||
      which == SolutionsToDelete::After) {
    const Result<unsigned int> s = solutionIndex(problem, solution);
    if (!s) {
      return std::unexpected(s.error());
    }
    sol = *s;
  }
  // which go; none: nothing changes, and no step is left (the change
  // audit, cleanup item 19.2: "those not taken apart" of solutions that
  // all are left a step that undid nothing)
  const auto goes = [which, sol](std::size_t i, const Solution& s) {
    switch (which) {
      case SolutionsToDelete::All:
        return true;
      case SolutionsToDelete::Before:
        return i < sol;
      case SolutionsToDelete::One:
        return i == sol;
      case SolutionsToDelete::After:
        return i > sol;
      case SolutionsToDelete::WithoutDisassembly:
        return s.getDisassemblyInfo() == nullptr;
      case SolutionsToDelete::Swaps2:
      case SolutionsToDelete::Swaps3:
        break;
    }
    return false;
  };
  bool any = false;
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions() && !any; i++) {
    any = goes(i, pr.getSavedSolution(i));
  }
  if (!any) {
    return {};
  }
  StepGuard g(*this, "Remove assemblies");
  touchProblem(*p);
  (void)pr.removeSolutionsIf(goes);
  lastChange_.problems = {problem};
  g.commit(kChangeSolutions);
  return {};
}

Result<void> Document::deleteSwaps(Id problem, unsigned int index, unsigned int limit,
                                   const SwapsToDelete& swaps) {
  Problem& pr = puzzle_->getProblem(index);
  const unsigned int n = pr.getNumberOfSavedSolutions();
  SwapGroups worked;
  const SwapGroups* found = swaps.found;
  if (found == nullptr) {
    Result<SwapGroups> r = findSwapsInOrder(*puzzle_, pr, limit, swaps.order);
    if (!r) {
      return std::unexpected(r.error());
    }
    worked = std::move(*r);
    found = &worked;
  }
  // each but a group's first goes
  std::vector<char> goes(n, 0);
  std::size_t listed = 0;
  for (const std::vector<unsigned int>& group : found->groups) {
    for (std::size_t k = 0; k < group.size(); k++) {
      SL_ASSERT_MSG(group[k] < n, "the groups found are of another list");
      goes[group[k]] = k > 0 ? 1 : 0;
    }
    listed += group.size();
  }
  SL_ASSERT_MSG(listed == n, "the groups found are of another list");
  if (std::ranges::find(goes, 1) == goes.end()) {
    return {};
  }
  StepGuard g(*this, limit == 2 ? "Remove swaps of 2 similar pieces"
                                : "Remove swaps of 2 or 3 similar pieces");
  touchProblem(index);
  (void)pr.removeSolutionsIf([&goes](std::size_t i, const Solution&) { return goes[i] != 0; });
  lastChange_.problems = {problem};
  g.commit(kChangeSolutions);
  return {};
}

Result<void> Document::deleteDisassemblies(Id problem, std::optional<Id> solution) {
  const Result<unsigned int> p = freeProblem(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  std::optional<unsigned int> one;
  if (solution) {
    const Result<unsigned int> s = solutionIndex(problem, *solution);
    if (!s) {
      return std::unexpected(s.error());
    }
    one = *s;
  }
  Problem& pr = puzzle_->getProblem(*p);
  StepGuard g(*this, "Remove disassemblies");
  for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
    if ((!one || *one == i) && pr.getSavedSolution(i).getDisassembly() != nullptr) {
      touchProblem(*p);
      pr.getSavedSolution(i).removeDisassembly();
    }
  }
  lastChange_.problems = {problem};
  g.commit(kChangeSolutions);
  return {};
}

Result<std::vector<Id>> Document::assembliesToShapes(Id problem, const AssemblyImport& opt) {
  if (Result<void> r = checkNotSolving(); !r) {
    return std::unexpected(r.error());
  }
  if (tilted()) {
    return fail(Errc::Unsupported, "a tilted puzzle's shapes are its board and its pieces");
  }
  const Result<unsigned int> p = problemIndex(problem);
  if (!p) {
    return std::unexpected(p.error());
  }
  std::optional<unsigned int> one;
  if (opt.solution) {
    const Result<unsigned int> s = solutionIndex(problem, *opt.solution);
    if (!s) {
      return std::unexpected(s.error());
    }
    one = *s;
  }
  std::optional<unsigned int> target;
  if (opt.addTo == AssemblyImport::AddTo::Problem) {
    if (!opt.target) {
      return fail(Errc::InvalidArgument, "no problem to add the pieces to");
    }
    const Result<unsigned int> t = problemIndex(*opt.target);
    if (!t) {
      return std::unexpected(t.error());
    }
    target = *t;
  }
  if (opt.addTo != AssemblyImport::AddTo::Nothing && (opt.min > opt.max || opt.max > kMaxPartCount)) {
    return fail(Errc::InvalidArgument, "the minimum is above the maximum");
  }

  // the shapes, filtered (as the original's dialog)
  const Problem& pr = puzzle_->getProblem(*p);
  const Symmetries& sym = puzzle_->getGridType().getSymmetries();
  std::vector<std::unique_ptr<Voxel>> shapes;
  VoxelTable table([&shapes](unsigned int i) -> const Voxel& { return *shapes[i]; });
  for (unsigned int s = 0; s < pr.getNumberOfSavedSolutions(); s++) {
    if (one && *one != s) {
      continue;
    }
    std::unique_ptr<Voxel> shape = pr.getSavedSolution(s).getAssembly().createSpace(*puzzle_, pr);
    if (!shape) {
      // (placements a file gave, far from each other: no shape is that large)
      return fail(Errc::InvalidArgument,
                  "the pieces of an assembly lie too far apart to make a shape of");
    }
    if (opt.dropDisconnected && !shape->connected(0, true, Voxel::kEmpty)) {
      continue;
    }
    const Symmetry ss = shape->selfSymmetries();
    if (opt.dropMirror && sym.symmetryContainsMirror(ss)) {
      continue;
    }
    if (opt.dropSymmetric && !unSymmetric(ss)) {
      continue;
    }
    if (opt.dropNonMillable && !isMillable(*shape)) {
      continue;
    }
    if (opt.dropNonNotchable && !isNotchable(*shape)) {
      continue;
    }
    const unsigned int cells = shape->countState(Voxel::kFilled);
    if (cells < opt.minCells || cells > opt.maxCells) {
      continue;
    }
    if (opt.dropIdentical && table.getSpace(*shape)) {
      continue;
    }
    shapes.push_back(std::move(shape));
    if (opt.dropIdentical) {
      table.addSpace(static_cast<unsigned int>(shapes.size() - 1));
    }
  }

  StepGuard g(*this, "Convert assemblies to pieces");
  touchWhole();
  endSessions();
  std::optional<unsigned int> dest = target;
  if (opt.addTo == AssemblyImport::AddTo::NewProblem) {
    dest = puzzle_->addProblem();
    const Id id = newId();
    ids_.problems.push_back(id);
    lastChange_.problems = {id};
  }
  // a problem given new pieces loses its solutions (setShapeMaximum counts
  // its list as changed): told as solutions (the change audit, cleanup
  // item 19.2: with the pieces added to a solved problem the Solver's list
  // was told nothing)
  const std::uint64_t version = target ? puzzle_->getProblem(*target).solutionsVersion() : 0;
  std::vector<Id> added;
  for (std::unique_ptr<Voxel>& shape : shapes) {
    const unsigned int i = puzzle_->addShape(std::move(shape));
    const Id id = newId();
    ids_.shapes.push_back(id);
    added.push_back(id);
    if (dest) {
      Problem& d = puzzle_->getProblem(*dest);
      d.setShapeMaximum(*puzzle_, i, opt.max);
      d.setShapeMinimum(*puzzle_, i, opt.min);
    }
  }
  if (target && puzzle_->getProblem(*target).solutionsVersion() != version) {
    lastChange_.what |= kChangeSolutions;
  }
  lastChange_.shapes = added;
  g.commit(kChangeShapes | kChangeProblems);
  return added;
}

}  // namespace sl::app
