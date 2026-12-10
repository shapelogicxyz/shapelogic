// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The tests' seam into a SolveSession (its friend): what the original's
// tests did by calling the solve thread's callback with starts of their
// choosing, and the session's tally of starts a search gave up on.

#include "shapelogic/model/assembly.h"
#include "shapelogic/solve/solve_session.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

namespace sl {

struct SolveSessionTestAccess {
  // The session as a run with `options` would have it, without a run.
  static void prime(SolveSession& s, const SolveOptions& options) {
    s.runOptions_ = options;
    s.action_ = options.disassemble ? SolveSession::Action::SaveSolutions
                                    : SolveSession::Action::SaveAssemblies;
    s.runStop_ = StopSource();
  }
  static bool offer(SolveSession& s, Assembly a) { return s.onAssembly(std::move(a)); }

  // As if the runs so far had given up on `starts` starts at a memory
  // limit of `states` arrangements (between two runs only).
  static void gaveUpAtMemory(SolveSession& s, unsigned int starts, std::uint64_t states) {
    s.slide_.startsCut = starts;
    s.slide_.memoryCut = true;
    s.slide_.memoryStates = states;
  }

  // As if a slide search's resume() had thrown: it set the "picking up"
  // clock and never cleared it (between two runs only).
  static void resumeThrew(SolveSession& s) {
    s.slide_.pickingUpSince.store(1, std::memory_order_relaxed);
  }

  // Told each line the session logs, on the thread that logs it (between
  // two runs only; empty for none).
  static void onLog(SolveSession& s, std::function<void(LogLevel, const std::string&)> hook) {
    s.logHook_ = std::move(hook);
  }

  // Told each slide search of a run as it is set up, right before it
  // begins, on the run's thread: a case sets what the options do not reach
  // and wraps the search's callbacks to land a request at a point of a move
  // (between two runs only; empty for none).
  static void onSearch(SolveSession& s, std::function<void(sliding::SlideSearch&)> hook) {
    s.searchHook_ = std::move(hook);
  }

  // Told as the assembly search of a sliding run that searches has stopped
  // at a start it found, before the run takes that start in, on the run's
  // thread: a save copy taken here is the solve at the position before the
  // start (between two runs only; empty for none).
  static void onFound(SolveSession& s, std::function<void()> hook) {
    s.foundHook_ = std::move(hook);
  }

  // About the bytes of saved solutions a save copy takes in one hold of the
  // lock (SolveSession::saveCopy): small, so that a copy of a few solutions
  // is taken in many parts with the run writing between them.
  static void saveChunk(SolveSession& s, std::size_t bytes) {
    s.saveChunkBytes_.store(bytes, std::memory_order_relaxed);
  }

  // An abort asked of the run under way as abort() asks it, from any
  // thread, without waiting for the run to end: abort() called once it has
  // ended does the rest.
  static void requestAbort(SolveSession& s) {
    StopSource stop;
    {
      const std::lock_guard<std::mutex> lock(s.runMutex_);
      stop = s.runStop_;
    }
    stop.request(StopKind::Abort);
  }
};

}  // namespace sl
