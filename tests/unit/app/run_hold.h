// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A run held at a point of its search (Hold), and a session's slide
// searches watched at each move (DepthWatch): what the cases that look at
// a document beside a live run (saves, the search folders in use) hold it
// with.

#include "../solve/solve_session_test_access.h"

#include "shapelogic/app/document.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_session.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>

namespace sl::test {

// A run held at a point of its search: the search's thread waits there
// until the case lets it go, so that the case saves beside (or looks at) a
// run that is active, where it says.
class Hold {
 public:
  // On the search's thread: tells the case, and waits to be let go.
  void arrive() {
    std::unique_lock<std::mutex> lock(mutex_);
    arrived_ = true;
    changed_.notify_all();
    changed_.wait(lock, [this] { return released_; });
  }
  // Waits until the run has arrived, or has ended without arriving.
  bool awaitArrival(const app::Document& d, app::Id p) {
    std::unique_lock<std::mutex> lock(mutex_);
    for (int i = 0; i < 60000 && !arrived_; i++) {
      changed_.wait_for(lock, std::chrono::milliseconds(1));
      if (!arrived_ && !isActive(d.solveState(p))) {
        break;
      }
    }
    return arrived_;
  }
  void release() {
    const std::lock_guard<std::mutex> lock(mutex_);
    released_ = true;
    changed_.notify_all();
  }

 private:
  std::mutex mutex_;
  std::condition_variable changed_;
  bool arrived_ = false;
  bool released_ = false;
};

// A session's slide searches watched (SolveSessionTestAccess::onSearch):
// `at(depth)` is called on the search's thread after the session was told
// that the search is `depth` moves deep. Made while no run is active, and
// kept for as long as the session runs.
struct DepthWatch {
  DepthWatch(SolveSession& s, std::function<void(std::uint64_t)> f) : at(std::move(f)) {
    SolveSessionTestAccess::onSearch(s, [this](sliding::SlideSearch& search) {
      search.onDepth = [this, told = search.onDepth](std::uint64_t depth) {
        if (told) {
          told(depth);
        }
        at(depth);
      };
    });
  }
  std::function<void(std::uint64_t)> at;
};

}  // namespace sl::test
