// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The tests' seam into a Document (its friend): a problem's solve session
// before its first run, so that a case can set the session's own seams
// (SolveSessionTestAccess) and hold a run at a point of its search; and the
// base the list of changes compares with.

#include "shapelogic/app/document.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <optional>

namespace sl::app {

struct DocumentTestAccess {
  // The session of a problem, made with `options` as solveStart makes it
  // when it has none; solveStart and solveResume then run on it.
  static SolveSession& session(Document& d, Id problem, const SolveOptions& options) {
    const Result<unsigned int> p = d.problemIndex(problem);
    REQUIRE(p.has_value());
    return d.sessionFor(*p, options);
  }

  // The base of the saved state (none when not known).
  static const std::optional<ChangeBase>& base(const Document& d) { return d.base_; }
};

}  // namespace sl::app
