// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Helpers for the app tests: documents from the fixtures, the undo / redo
// round trip every command is checked with, a disassembly given the
// orientations a file without <dt> dropped, and the swaps fixture with
// copies of a solution by a turn alone.

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/base/clone_ptr.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace sl::test {

/// Settings for a document whose written bytes a test compares with a
/// recording or with io::writePuzzle: the format's mark as the version its
/// files get (decision 0062), as those have, not this build's release.
inline app::DocumentSettings formatSettings() {
  app::DocumentSettings s;
  s.fileVersion = std::string(io::kFormatVersion);
  return s;
}

/// A document on a fixture puzzle.
inline app::Document openFixture(const std::string& name, app::DocumentSettings settings = {}) {
  Result<app::Document> d = app::Document::open("tests/data/puzzles/" + name, std::move(settings));
  REQUIRE(d.has_value());
  return std::move(*d);
}

/// What a document holds: the file it saves and its ids.
struct DocState {
  std::string file;
  std::vector<app::Id> shapes;
  std::vector<app::Id> colors;
  std::vector<app::Id> problems;
  std::vector<app::Id> rodSets;
  bool operator==(const DocState&) const = default;
};

inline DocState state(const app::Document& d) {
  return DocState{io::writePuzzle(d.puzzle()), d.shapeIds(), d.colorIds(), d.problemIds(),
                  d.rodSetIds()};
}

/// Runs a command that must change the document, then checks that undo
/// gives the document back byte for byte (and its ids), and redo the
/// edited one; the revision goes up with each. Returns what the command
/// returned.
template <class F>
auto roundTrip(app::Document& d, F&& cmd) {
  const DocState before = state(d);
  const std::uint64_t rev = d.revision();
  auto r = std::forward<F>(cmd)(d);
  REQUIRE(r.has_value());
  const DocState after = state(d);
  CHECK(after != before);
  CHECK(d.revision() > rev);
  CHECK(d.dirty());
  REQUIRE(d.canUndo());

  REQUIRE(d.undo().has_value());
  CHECK(state(d) == before);
  REQUIRE(d.redo().has_value());
  CHECK(state(d) == after);
  return r;
}

/// Runs a command that must be refused with `code` and change nothing.
template <class F>
void refused(app::Document& d, Errc code, F&& cmd) {
  const DocState before = state(d);
  const std::uint64_t rev = d.revision();
  const std::size_t steps = d.history().undo.size();
  auto r = std::forward<F>(cmd)(d);
  REQUIRE_FALSE(r.has_value());
  CHECK(r.error().code == code);
  CHECK(state(d) == before);
  CHECK(d.revision() == rev);
  CHECK(d.history().undo.size() == steps);
}

/// A copy of a disassembly tree without turns whose states carry
/// orientations: every piece in its transformation in `assm`, as the solve
/// that found it stored it before a file without <dt> dropped them.
inline Separation withOrientations(const Separation& t, const Assembly& assm) {
  ClonePtr<Separation> removed;
  ClonePtr<Separation> left;
  if (t.getRemoved() != nullptr) {
    removed = ClonePtr<Separation>(
        std::make_unique<Separation>(withOrientations(*t.getRemoved(), assm)));
  }
  if (t.getLeft() != nullptr) {
    left = ClonePtr<Separation>(std::make_unique<Separation>(withOrientations(*t.getLeft(), assm)));
  }
  Separation out(std::move(removed), std::move(left), t.getPieces());
  std::vector<int> dt;
  dt.reserve(t.getPieceNumber());
  for (unsigned int i = 0; i < t.getPieceNumber(); i++) {
    dt.push_back(static_cast<int>(assm.getTransformation(t.getPieceName(i))));
  }
  for (unsigned int k = 0; k < t.getNumStates(); k++) {
    State st = t.getState(k);
    st.setOrientations(dt);
    out.appendState(std::move(st));
  }
  return out;
}

/// The swaps fixture, the bevel tray of 43 solutions, with its solution #1
/// saved twice more: turned in the tray's plane (#44) and turned over
/// (#45), each the same solution by a turn alone, which a list saved with
/// more copies kept than its Solver settings say can hold.
inline Puzzle bevelWithTurnedCopies() {
  Puzzle p = openFixture("swaps/SquareDissection-bevel1.xmpuzzle").puzzle();
  Problem& pr = p.getProblem(0);
  const Voxel& result = p.getShape(pr.getResultId());
  REQUIRE(result.boundZ1() == result.boundZ2());
  const app::SolutionKeyer keyer(p, pr, app::solutionSymmetry(p, pr));
  // the first rotation that keeps the tray's face up, and the first that
  // turns it over
  std::array<std::optional<unsigned char>, 2> turns;
  for (const app::SolutionTurn& t : keyer.turns()) {
    int x = 0;
    int y = 0;
    int z = 1;
    if (t.mirror || t.transformation == 0) {
      continue;
    }
    result.transformPoint(&x, &y, &z, t.transformation);
    std::optional<unsigned char>& slot = turns[z > 0 ? 0 : 1];
    if (z != 0 && !slot) {
      slot = t.transformation;
    }
  }
  std::vector<Assembly> list;
  for (unsigned int s = 0; s < pr.getNumberOfSavedSolutions(); s++) {
    list.push_back(pr.getSavedSolution(s).getAssembly());
  }
  for (const std::optional<unsigned char>& t : turns) {
    REQUIRE(t.has_value());
    Assembly turned = list.front();
    REQUIRE(turned.transform(*t, p, pr, nullptr));
    list.push_back(std::move(turned));
  }
  pr.removeAllSolutions();
  pr.markSolving();
  for (std::size_t k = 0; k < list.size(); k++) {
    pr.addSolution(std::move(list[k]), std::uint64_t{k});
  }
  pr.finishedSolving();
  return p;
}

}  // namespace sl::test
