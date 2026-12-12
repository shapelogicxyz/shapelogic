// SPDX-License-Identifier: GPL-3.0-or-later
#include "shapelogic/solve/slide_forecast.h"

#include "shapelogic/model/problem.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace sl::sliding {

namespace {

std::uint64_t clampMs(double ms) {
  if (!(ms > 0)) {
    return 0;
  }
  if (ms >= static_cast<double>(kForecastMaxMs)) {
    return kForecastMaxMs;
  }
  return static_cast<std::uint64_t>(std::llround(ms));
}

// The growth from the newest ratios of moves long enough to time: the
// times rise and fall with the levels' sizes, so the newest say most. 0
// when no two measurable moves follow one another.
double growthOf(const std::vector<std::uint64_t>& levelMs) {
  double logSum = 0;
  unsigned int ratios = 0;
  for (std::size_t k = levelMs.size(); k >= 2 && ratios < kForecastWindow; k--) {
    const std::uint64_t now = levelMs[k - 1];
    const std::uint64_t before = levelMs[k - 2];
    if (now < kMeasurableMs || before < kMeasurableMs || now == kUntimedMs ||
        before == kUntimedMs) {
      continue;
    }
    logSum += std::log(static_cast<double>(now) / static_cast<double>(before));
    ratios++;
  }
  return ratios == 0 ? 0 : std::exp(logSum / ratios);
}

// The newest timed move, from 1 (there is one where the growth is above 0:
// it has two).
std::size_t newestTimed(const std::vector<std::uint64_t>& levelMs) {
  std::size_t base = levelMs.size();
  while (levelMs[base - 1] == kUntimedMs) {
    base--;
  }
  return base;
}

// A part of a move `done` of `total` through after `ms`: how long the whole
// part takes at that rate; none while it has run under kMoveRateMs or, with
// `share`, less than one in `share` of it is done.
std::optional<double> wholeAtRate(std::uint64_t done, std::uint64_t total, std::uint64_t ms,
                                  std::uint64_t share) {
  if (total == 0 || done == 0 || ms < kMoveRateMs) {
    return std::nullopt;
  }
  if (done >= total) {
    return static_cast<double>(ms);
  }
  if (share != 0 && done < total / share) {
    return std::nullopt;
  }
  return static_cast<double>(ms) * static_cast<double>(total) / static_cast<double>(done);
}

}  // namespace

SlideForecast slideForecast(const std::vector<std::uint64_t>& levelMs, std::uint64_t runningMs) {
  SlideForecast f;
  f.levelMs = levelMs;
  f.depth = levelMs.size();
  f.runningMs = runningMs;

  f.growth = growthOf(levelMs);
  if (!(f.growth > 0)) {
    f.growth = 0;
    return f;
  }

  // from the newest timed move
  const std::size_t base = newestTimed(levelMs);
  double level = std::max<double>(static_cast<double>(levelMs[base - 1]), 1.0);
  double total = 0;
  // the rows move with the search: the first multiple of five past its
  // depth and the ten after it
  const std::uint64_t last = (f.depth / kForecastEvery + 1 + kForecastAhead) * kForecastEvery;
  for (std::uint64_t d = base + 1; d <= last; d++) {
    level *= f.growth;
    if (d <= f.depth) {
      // searched already, untimed
      continue;
    }
    if (d == f.depth + 1) {
      // the move under way takes at least as long as it has run
      level = std::max(level, static_cast<double>(runningMs));
    }
    total += level;
    if (d % kForecastEvery == 0) {
      f.estimates.push_back({d, clampMs(level),
                             clampMs(total - static_cast<double>(runningMs))});
    }
  }
  return f;
}

std::uint64_t slideNextLevelMs(const std::vector<std::uint64_t>& levelMs) {
  const double growth = growthOf(levelMs);
  if (!(growth > 0)) {
    return 0;
  }
  const std::size_t base = newestTimed(levelMs);
  double level = std::max<double>(static_cast<double>(levelMs[base - 1]), 1.0);
  for (std::size_t d = base; d <= levelMs.size(); d++) {
    level *= growth;
  }
  return clampMs(level);
}

SlideMoveEstimate slideMoveEstimate(const SlideMoveNow& now) {
  SlideMoveEstimate est;
  if (now.stage == SlideMoveStage::None) {
    // between two moves: nothing to cut, and no move to tell the end of
    return est;
  }
  est.cut = now.cut;
  if (est.cut && now.keeps) {
    // the move's work so far is kept: lost is what a pause costs besides
    // (the flush), or the merge into the visited sets it cuts, made again
    // beside a move with nothing left to expand
    est.kept = SlideMoveKept{.workMs = now.earlierMs + now.runningMs,
                             .bytes = now.keptBytes + now.heldBytes};
    std::uint64_t lost = 0;
    if (now.stage == SlideMoveStage::Expanding) {
      lost = (now.heldBytes + kFlushBytesPerMs - 1) / kFlushBytesPerMs;
    } else if (now.stage == SlideMoveStage::Visited) {
      lost = now.visitedMs;
    }
    est.lostMs = std::min(lost, now.runningMs);
  } else {
    est.lostMs = est.cut ? now.runningMs : 0;
  }

  const unsigned int passes = std::max(now.passes, 1U);
  const double later = passes - std::clamp(now.pass, 1U, passes);
  const auto ms = [](std::uint64_t v) { return static_cast<double>(v); };
  const SlideLevelSplit& split = now.same.passes != 0 ? now.same : now.other;
  // (the pass's threads may still write what they hold: while it expands,
  // and beside the wait for the merge into the visited sets)
  const bool writing =
      now.stage == SlideMoveStage::Expanding || now.stage == SlideMoveStage::Visited;

  // One pass's expansion (every pass goes through the whole level), the
  // threads' writing apart. Of a pass that went on from what a pause kept
  // (takenUp), what this run expands of it: the rest of the level, at the
  // rate of the arrangements it expanded itself. A later pass, the passes
  // done and the last whole level's split are of a whole level, which is to
  // that rest as `wholeLevel`.
  const std::uint64_t takenUp = std::min(now.takenUp, std::min(now.done, now.total));
  const double wholeLevel =
      takenUp != 0 && takenUp < now.total
          ? static_cast<double>(now.total) / static_cast<double>(now.total - takenUp)
          : 1.0;
  std::optional<double> expand;
  if (now.stage != SlideMoveStage::Expanding || (now.total != 0 && now.done >= now.total)) {
    expand = ms(now.expandMs);
  } else {
    expand = wholeAtRate(now.done - takenUp, now.total - takenUp, now.expandMs, kMoveRateShare);
    if (!expand && now.passesDone > 0) {
      // (too early to tell: as long as the passes before it took)
      expand = std::max(ms(now.doneExpandMs) / now.passesDone / wholeLevel, ms(now.expandMs));
    }
  }
  // The pass's writing, whole: to its expansion as the passes done had it,
  // or the last whole level; with neither, as this pass has it so far. Never
  // less than is written already.
  double write = ms(now.writeMs);
  if (expand && writing) {
    if (now.passesDone > 0 && now.doneExpandMs != 0) {
      write = *expand * ms(now.doneWriteMs) / ms(now.doneExpandMs);
    } else if (split.passes != 0 && split.expandMs != 0) {
      write = *expand * ms(split.writeMs) / ms(split.expandMs);
    } else if (now.expandMs != 0) {
      write = *expand * ms(now.writeMs) / ms(now.expandMs);
    }
    write = std::max(write, ms(now.writeMs));
  }
  // What is left of this pass before its merges, and a later pass's whole.
  const double expandLeft =
      expand && writing ? std::max(*expand - ms(now.expandMs), 0.0) + (write - ms(now.writeMs))
                        : 0.0;
  const double passWhole = expand ? (*expand + write) * wholeLevel : 0.0;

  // One pass's merges: as the passes done had them, or as the last whole
  // level's merges were against one expansion of it, a pass taking its
  // share of them. What follows the last pass (the tail): as that level's
  // was against one expansion of it.
  std::optional<double> merge;
  double tail = 0;
  // (one expansion of this level against one of that)
  const std::optional<double> scale =
      expand && split.passes != 0 && split.expandMs != 0
          ? std::optional<double>(*expand * wholeLevel * split.passes / ms(split.expandMs))
          : std::nullopt;
  if (now.passesDone > 0) {
    merge = ms(now.doneMergeMs) / now.passesDone;
  } else if (scale) {
    merge = ms(split.mergeMs) * *scale / passes;
  }
  if (scale) {
    tail = ms(split.tailMs) * *scale;
  }

  // The time left, where every part of it is known; and the parts known
  // without the merges (`atLeast`), which no other basis may go below.
  std::optional<double> left;
  double atLeast = 0;
  SlideLeftFrom from = SlideLeftFrom::None;
  switch (now.stage) {
    case SlideMoveStage::None:
      break;
    case SlideMoveStage::Expanding: {
      if (!expand) {
        break;
      }
      double pass = expandLeft;
      if (now.visitedDone < now.visitedTotal) {
        // the wait for the merge beside it, where that ends later
        const std::optional<double> visited =
            wholeAtRate(now.visitedDone, now.visitedTotal, now.visitedMs, 0);
        if (!visited) {
          atLeast = pass + later * passWhole;
          break;
        }
        pass = std::max(pass, *visited - ms(now.visitedMs));
      }
      atLeast = pass + later * passWhole;
      if (merge) {
        left = pass + *merge + later * (passWhole + *merge) + tail;
        from = SlideLeftFrom::Progress;
      }
      break;
    }
    case SlideMoveStage::Visited: {
      // (whole already: the expansion's last blocks are being written)
      const std::optional<double> visited =
          now.visitedDone >= now.visitedTotal
              ? ms(now.visitedMs)
              : wholeAtRate(now.visitedDone, now.visitedTotal, now.visitedMs, 0);
      if (!visited || !expand) {
        break;
      }
      const double wait = std::max(*visited - ms(now.visitedMs), expandLeft);
      atLeast = wait + later * passWhole;
      if (merge) {
        left = wait + *merge + later * (passWhole + *merge) + tail;
        from = SlideLeftFrom::Phase;
      }
      break;
    }
    case SlideMoveStage::Merging: {
      // The merges' counts say too little by themselves: a merge of many
      // runs is made in stages, each going through the keys again, and its
      // total holds a stage only once that stage has begun, so its rate
      // tells less than is left (measured: under half of it). What they
      // give is a floor; the time comes from how long the merges of the
      // passes before took, or the last whole level's against its
      // expansion, less the time these have run.
      const std::optional<double> atRate =
          wholeAtRate(now.phaseDone, now.phaseTotal, now.phaseMs, kMoveRateShare);
      // (the passes to come expand and write as long as this one did)
      const double expansions = later * passWhole;
      atLeast = expansions;
      if (!merge) {
        if (atRate) {
          atLeast += *atRate - ms(now.phaseMs);
        }
        break;
      }
      const double rest = std::max(*merge - ms(now.phaseMs),
                                   atRate ? *atRate - ms(now.phaseMs) : 0.0);
      left = rest + expansions + later * *merge + tail;
      from = SlideLeftFrom::Phase;
      break;
    }
    case SlideMoveStage::Goal: {
      // (the search ends with this pass: nothing follows it)
      if (const std::optional<double> whole =
              wholeAtRate(now.phaseDone, now.phaseTotal, now.phaseMs, kMoveRateShare)) {
        left = *whole - ms(now.phaseMs);
        from = SlideLeftFrom::Phase;
      }
      break;
    }
  }
  // A move under way is never told as having nothing left: where its parts
  // come to no time (merges past the time they were given, their counts
  // saying nothing), that basis does not know.
  if (left && clampMs(*left) == 0) {
    left.reset();
    from = SlideLeftFrom::None;
  }
  if (!left && now.stage != SlideMoveStage::Goal) {
    // What the moves before give the move: the last whole level's time by
    // the sizes of the two levels (as many expansions as this one's
    // passes), else the forecast's.
    double whole = ms(now.forecastMs);
    if (split.passes != 0 && split.level != 0 && now.total != 0) {
      whole = ((ms(split.expandMs) + ms(split.writeMs)) / split.passes * passes +
               ms(split.mergeMs) + ms(split.tailMs)) *
              ms(now.total) / ms(split.level);
    }
    if (whole > ms(now.runningMs) && clampMs(whole - ms(now.runningMs)) != 0) {
      left = std::max(whole - ms(now.runningMs), atLeast);
      from = SlideLeftFrom::Growth;
    }
  }
  if (left) {
    est.leftMs = clampMs(*left);
    est.leftFrom = from;
  }
  return est;
}

}  // namespace sl::sliding
