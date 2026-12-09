// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from src/lib/puzzle.cpp (with its rod sets: the constructor,
// addRodSet, removeRodSet, exchangeRodSets).

#include "shapelogic/model/puzzle.h"

#include <algorithm>
#include <utility>

namespace sl {

Puzzle::Puzzle(GridType gt) : gt_(gt) {
  if (gt_.getType() == GridKind::Stacking) {
    rodSets_.emplace_back();
  }
}

unsigned int Puzzle::addShape(std::unique_ptr<Voxel> p) {
  SL_ASSERT(p != nullptr);
  SL_ASSERT(p->getGridType() == gt_);
  if (p->getUid() == 0) {
    p->renewUid();
  }
  shapes_.emplace_back(std::move(p));
  return static_cast<unsigned int>(shapes_.size() - 1);
}

unsigned int Puzzle::addShape(unsigned int sx, unsigned int sy, unsigned int sz) {
  return addShape(gt_.makeVoxel(sx, sy, sz, Voxel::kEmpty));
}

void Puzzle::removeShape(unsigned int idx) {
  SL_ASSERT(idx < shapes_.size());

  // first the problems, then the shape itself
  for (ClonePtr<Problem>& p : problems_) {
    p->removeShape(idx);
  }

  shapes_.erase(shapes_.begin() + idx);
}

void Puzzle::setTray(std::optional<tilted::Tray> tray) {
  SL_ASSERT(!tray || (tray->valid() && gt_.getType() == GridKind::Bricks));
  tray_ = std::move(tray);
}

unsigned int Puzzle::addImage(const ImageInfo& info, std::string bytes) {
  for (const PuzzleImage& im : images_) {
    if (im.type == info.type && *im.bytes == bytes) {
      return im.id;
    }
  }
  unsigned int id = 0;
  for (const PuzzleImage& im : images_) {
    id = std::max(id, im.id + 1);
  }
  std::string hash = imageHash(bytes);
  images_.push_back(PuzzleImage{id, info.type, info.width, info.height,
                                std::make_shared<const std::string>(std::move(bytes)),
                                std::move(hash)});
  return id;
}

const PuzzleImage* Puzzle::findImage(int id) const {
  for (const PuzzleImage& im : images_) {
    if (static_cast<int>(im.id) == id) {
      return &im;
    }
  }
  return nullptr;
}

bool Puzzle::imageUsed(unsigned int id) const {
  for (const ClonePtr<Voxel>& v : shapes_) {
    for (const ShapeImages* stack : {&v->getImages(), &v->getBorder().images}) {
      for (const ShapeImage& im : *stack) {
        if (im.id == static_cast<int>(id)) {
          return true;
        }
      }
    }
  }
  return false;
}

std::unique_ptr<Voxel> Puzzle::replaceShape(unsigned int idx, std::unique_ptr<Voxel> v) {
  SL_ASSERT(idx < shapes_.size());
  SL_ASSERT(v != nullptr);
  SL_ASSERT(v->getGridType() == gt_);
  std::unique_ptr<Voxel> old = shapes_[idx].release();
  shapes_[idx].reset(std::move(v));
  return old;
}

void Puzzle::exchangeShapes(unsigned int s1, unsigned int s2) {
  SL_ASSERT(s1 < shapes_.size());
  SL_ASSERT(s2 < shapes_.size());

  std::swap(shapes_[s1], shapes_[s2]);

  for (ClonePtr<Problem>& p : problems_) {
    p->exchangeShapes(s1, s2);
  }
}

unsigned int Puzzle::addColor(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
  SL_ASSERT(colors_.size() < kMaxColors);  // color 0 is "none"
  colors_.push_back(static_cast<std::uint32_t>(r) | static_cast<std::uint32_t>(g) << 8 |
                    static_cast<std::uint32_t>(b) << 16);
  return static_cast<unsigned int>(colors_.size() - 1);
}

void Puzzle::removeColor(unsigned int col) {
  SL_ASSERT(col >= 1 && col <= colors_.size());

  // the shapes stop using the color, higher colors move down
  for (ClonePtr<Voxel>& shape : shapes_) {
    const Voxel::BatchEdit batch(*shape);
    for (unsigned int p = 0; p < shape->getXYZ(); p++) {
      if (shape->getState(p) != Voxel::kEmpty) {
        if (shape->getColor(p) == col) {
          shape->setColor(p, 0);
        } else if (shape->getColor(p) > col) {
          shape->setColor(p, shape->getColor(p) - 1);
        }
      }
    }
  }

  // the color rules: drop those with the color, renumber the higher ones
  const auto n = static_cast<unsigned int>(colors_.size());
  for (ClonePtr<Problem>& pp : problems_) {
    Problem& prob = *pp;
    for (unsigned int c = 0; c <= n; c++) {
      prob.disallowPlacement(*this, col, c);
      prob.disallowPlacement(*this, c, col);
    }

    for (unsigned int c1 = col + 1; c1 <= n; c1++) {
      for (unsigned int c2 = 0; c2 <= n; c2++) {
        if (prob.placementAllowed(*this, c1, c2)) {
          prob.disallowPlacement(*this, c1, c2);
          prob.allowPlacement(*this, c1 - 1, c2);
        }
      }
    }

    for (unsigned int c1 = col + 1; c1 <= n; c1++) {
      for (unsigned int c2 = 0; c2 <= n; c2++) {
        if (prob.placementAllowed(*this, c2, c1)) {
          prob.disallowPlacement(*this, c2, c1);
          prob.allowPlacement(*this, c2, c1 - 1);
        }
      }
    }
  }

  colors_.erase(colors_.begin() + (col - 1));
}

void Puzzle::changeColor(unsigned int idx, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
  SL_ASSERT(idx < colors_.size());
  colors_[idx] = static_cast<std::uint32_t>(r) | static_cast<std::uint32_t>(g) << 8 |
                 static_cast<std::uint32_t>(b) << 16;
}

Rgb Puzzle::getColor(unsigned int idx) const {
  SL_ASSERT(idx < colors_.size());
  const std::uint32_t c = colors_[idx];
  return Rgb{static_cast<std::uint8_t>(c & 0xFF), static_cast<std::uint8_t>((c >> 8) & 0xFF),
             static_cast<std::uint8_t>((c >> 16) & 0xFF)};
}

unsigned int Puzzle::addProblem() {
  Problem p;
  p.renewUid();
  return appendProblem(std::move(p));
}

unsigned int Puzzle::addProblem(const Problem& prob) {
  Problem copy = prob.copyDefinition();

  // a problem from another puzzle may name shapes this one does not have
  copy.dropShapesFrom(getNumberOfShapes());

  return appendProblem(std::move(copy));
}

unsigned int Puzzle::appendProblem(Problem prob) {
  problems_.emplace_back(std::make_unique<Problem>(std::move(prob)));
  return static_cast<unsigned int>(problems_.size() - 1);
}

unsigned int Puzzle::addRodSet(const stacking::RodSet& set) {
  rodSets_.push_back(set);
  return static_cast<unsigned int>(rodSets_.size() - 1);
}

void Puzzle::removeRodSet(unsigned int idx) {
  SL_ASSERT(idx < rodSets_.size());
  for (ClonePtr<Problem>& pp : problems_) {
    Problem& p = *pp;
    const unsigned int id = p.getRodSetId();
    if (id == idx) {
      p.clearRodSet();
    } else if (id != stacking::kNoRodSet && id > idx) {
      p.setRodSetId(id - 1);
    }
  }
  rodSets_.erase(rodSets_.begin() + idx);
}

void Puzzle::exchangeRodSets(unsigned int a, unsigned int b) {
  SL_ASSERT(a < rodSets_.size());
  SL_ASSERT(b < rodSets_.size());
  std::swap(rodSets_[a], rodSets_[b]);
  for (ClonePtr<Problem>& pp : problems_) {
    Problem& p = *pp;
    const unsigned int id = p.getRodSetId();
    if (id == a) {
      p.setRodSetId(b);
    } else if (id == b) {
      p.setRodSetId(a);
    }
  }
}

void Puzzle::removeProblem(unsigned int p) {
  SL_ASSERT(p < problems_.size());
  problems_.erase(problems_.begin() + p);
}

void Puzzle::exchangeProblems(unsigned int p1, unsigned int p2) {
  SL_ASSERT(p1 < problems_.size());
  SL_ASSERT(p2 < problems_.size());
  std::swap(problems_[p1], problems_[p2]);
}

}  // namespace sl
